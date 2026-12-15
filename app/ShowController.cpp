// SPDX-License-Identifier: AGPL-3.0-or-later
#include <nlohmann/json.hpp>
#include "ShowController.h"
#include "WorkspaceSync.h"
#include "Speech.h"
#include "CrashGuard.h"

#include <avc/Rehearsal.h>

#include <mutex>
#include "ExtraAudioDevices.h"

#include <avc/CueTools.h>

#include "Theme.h"
#include "ShowControl.h"
#include "PluginHost.h"

#include <avc/LightCommand.h>
#include "video/FfmpegAudio.h"

namespace avc::app
{
using ui::tr;

namespace
{
    std::array<std::string, 5> settingsParts (const Workspace& w)
    {
        Workspace only (false); // nur die Einstellungen schreiben, nicht alle Cues
        only.settings = w.settings;
        auto root = nlohmann::json::parse (only.toJson (false), nullptr, false);
        auto set = root.is_object() ? root.value ("settings", nlohmann::json::object()) : nlohmann::json::object();
        auto take = [&set] (const char* key)
        {
            const auto v = set.value (key, nlohmann::json()).dump();
            set.erase (key);
            return v;
        };
        std::array<std::string, 5> p;
        p[0] = take ("patches") + take ("masterEffects") + take ("auditionPatch");
        p[1] = take ("stages");
        p[2] = take ("light");
        p[3] = take ("networkPatches");
        for (auto* display : { "templates", "columns", "lock", "startSimple", "memoColumns", "schedule", "scheduleWarnMinutes" })
            set.erase (display);
        p[4] = set.dump();
        return p;
    }
}

// ----------------------------------------------------------------- Takte

class ShowController::TickThread : public juce::HighResolutionTimer
{
public:
    explicit TickThread (ShowController& o) : owner (o) { startTimer (2); }
    ~TickThread() override { stopTimer(); }
    void hiResTimerCallback () override { owner.engineTick(); }

private:
    ShowController& owner;
};

class ShowController::NullAudioThread : public juce::Thread
{
public:
    explicit NullAudioThread (ShowController& o) : juce::Thread ("AVC Ersatz-Audiotakt"), owner (o)
    {
        buffer.setSize (2, 4096);
        startThread (juce::Thread::Priority::high);
    }
    ~NullAudioThread() override { stopThread (2000); }

    void run () override
    {
        double cursor = -1.0;
        while (! threadShouldExit())
        {
            wait (5);
            if (owner.deviceActive.load())
            {
                cursor = -1.0;
                continue;
            }
            std::unique_lock<std::mutex> g (owner.processLock, std::try_to_lock);
            if (! g.owns_lock() || owner.deviceActive.load())
                continue;
            const double t = owner.engineClock.now();
            if (cursor < 0.0 || t - cursor > 1.0)
                cursor = t;
            const double rate = owner.audioEngine.sampleRate();
            int n = (int) std::floor ((t - cursor) * rate);
            while (n > 0)
            {
                const int chunk = std::min (n, buffer.getNumSamples());
                owner.audioEngine.process (buffer.getArrayOfWritePointers(), 2, chunk, cursor);
                cursor += chunk / rate;
                n -= chunk;
            }
        }
    }

private:
    ShowController& owner;
    juce::AudioBuffer<float> buffer;
};

// ----------------------------------------------------------------- Aufbau

ShowController::ShowController()
{
    fileLogger.reset (juce::FileLogger::createDefaultAppLogger ("AVC Studio", "avc-studio.log", tr ("AVC Studio – Protokoll"), 512 * 1024));

    fileCache.setFallbackDecoder ([] (const std::string& path, std::string& err) { return media::decodeAudioWithFfmpeg (path, err); });
    appHost = std::make_unique<AppHost> (ws, audioEngine, fileCache, videoEngine);
    appHost->log = [this] (const juce::String& t) { log (t); };
    pluginLibrary = std::make_unique<PluginLibrary>();
    cueEngine = std::make_unique<Engine> (ws, *appHost);
    cueEngine->setLookahead (0.03);
    cueEngine->setLogger ([this] (const std::string& m) { log (juce::String::fromUTF8 (m.c_str())); });
    stageManager = std::make_unique<media::StageManager> (videoEngine, engineClock);
    showControl = std::make_unique<ShowControl> (*this, engineClock);
    appHost->setShowControl (showControl.get());
    appHost->setDmx (&dmxEngine);
    appHost->setPreviewDmx (&previewDmxEngine);

    audioEngine.prepare (48000.0, 4096);
    extraDevices = std::make_unique<ExtraAudioDevices> (audioEngine, [this] (const juce::String& t) { log (t); });
    applyPatchesAndStages();

    const auto err = deviceManager.initialiseWithDefaultDevices (0, 2);
    if (err.isNotEmpty())
        log (tr ("Audiogerät: ") + err);
    deviceManager.addAudioCallback (this);
    deviceManager.addChangeListener (this);

    nullAudio = std::make_unique<NullAudioThread> (*this);
    tickThread = std::make_unique<TickThread> (*this);
    // Prüfläufe (Bildschirmfotos, AVC_NO_RECOVERY) sollen keinen Sitzungsmarker hinterlassen
    trackSession = juce::SystemStats::getEnvironmentVariable ("AVC_SHOT", {}).isEmpty()
                   && juce::SystemStats::getEnvironmentVariable ("AVC_NO_RECOVERY", {}).isEmpty();
    startTimer (250);
    log (tr ("AVC Studio gestartet"));
}

ShowController::~ShowController()
{
    *alive = false;
    syncReceiver.reset();
    syncSender.reset();
    cancelPendingUpdate();
    stopTimer();
    deviceManager.removeChangeListener (this);
    tickThread.reset();
    deviceManager.removeAudioCallback (this); // zuerst: der Audio-Thread nutzt showControl
    deviceManager.closeAudioDevice();
    // Plugins vor der Plugin-Bibliothek freigeben
    {
        Guard g (lock);
        cueEngine->stopAll (now());
        appHost->effectPool.clear();
    }
    extraDevices->closeAll();
    audioEngine.releaseEffects();
    masterChain.reset();
    patchChains.clear();
    appHost->setShowControl (nullptr);
    showControl.reset();
    nullAudio.reset();
    stageManager.reset();
}

// ----------------------------------------------------------------- Audio

void ShowController::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    std::lock_guard<std::mutex> g (processLock);
    deviceRate = device->getCurrentSampleRate();
    audioEngine.prepare (deviceRate, std::max (4096, device->getCurrentBufferSizeSamples() * 2));
    deviceActive.store (true);
    // Zusatzgeräte an Rate und Blockgröße des Hauptgeräts anpassen
    // Effekte (Plugins, Master) für die neue Abtastrate neu aufbauen – nach einem Gerätewechsel ist sie womöglich anders
    juce::MessageManager::callAsync ([this] { updateExtraDevices (true); requestEffectRefresh(); });
    log (tr ("Audiogerät gestartet: ") + device->getName() + " (" + juce::String (deviceRate, 0) + " Hz, "
         + juce::String (device->getCurrentBufferSizeSamples()) + " Samples)");
}

void ShowController::audioDeviceStopped ()
{
    engineClock.deviceStopped();
    std::lock_guard<std::mutex> g (processLock);
    deviceActive.store (false);
    audioEngine.prepare (48000.0, 4096);
}

void ShowController::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                                                       int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals; // Denormalzahlen in Hall und Filtern würden sonst die Rechenzeit vervielfachen
    lastCallbackMs.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    std::unique_lock<std::mutex> g (processLock, std::try_to_lock);
    if (! g.owns_lock() || ! deviceActive.load())
    {
        for (int c = 0; c < numOutputs; ++c)
            if (outputs[c] != nullptr)
                juce::FloatVectorOperations::clear (outputs[c], numSamples);
        return;
    }
    const double t = engineClock.beginBlock (numSamples, deviceRate);
    audioEngine.process (inputs, numInputs, outputs, numOutputs, numSamples, t);
    if (showControl != nullptr) showControl->processAudioInput (inputs, numInputs, numSamples, audioEngine.sampleRate());
}

void ShowController::engineTick ()
{
    Guard g (lock);
    appHost->poll (engineClock.now()); // Cues, deren Datei beim GO noch geladen hat
    cueEngine->tick (engineClock.now());
    // Hauptrechner: Lebenszeichen an den Backup, unabhängig von der Oberfläche
    const auto ms = juce::Time::getMillisecondCounter();
    const auto& c = ws.settings.control;
    if (c.backupEnabled && ! c.backupReceive && ms - lastHeartbeatSentMs >= 250
        && ms - lastUiMs.load() < 3000) // hängt die Oberfläche, soll der Backup übernehmen
    {
        lastHeartbeatSentMs = ms;
        mirror ("/avc/heartbeat");
    }
}

void ShowController::applyAudioDevice ()
{
    const auto& s = ws.settings;
    if (s.audioDeviceName.empty() && s.audioDeviceType.empty())
        return;
    if (! s.audioDeviceType.empty())
        deviceManager.setCurrentAudioDeviceType (juce::String::fromUTF8 (s.audioDeviceType.c_str()), true);
    auto setup = deviceManager.getAudioDeviceSetup();
    if (! s.audioDeviceName.empty())
        setup.outputDeviceName = juce::String::fromUTF8 (s.audioDeviceName.c_str());
    setup.inputDeviceName = {};
    setup.sampleRate = s.sampleRate;
    setup.bufferSize = s.bufferSize;
    setup.useDefaultOutputChannels = false;
    setup.outputChannels.clear();
    setup.outputChannels.setRange (0, std::max (1, s.deviceOutputs), true);
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    if (s.deviceInputs > 0)
        setup.inputChannels.setRange (0, s.deviceInputs, true);
    if (! s.audioDeviceName.empty()) // auch wenn es gerade fehlt: warnen und darauf warten
        deviceWatch.want (deviceManager.getCurrentAudioDeviceType().toStdString(), s.audioDeviceName);
    const auto err = deviceManager.setAudioDeviceSetup (setup, true);
    if (err.isNotEmpty())
        log (tr ("Audiogerät konnte nicht geöffnet werden: ") + err);
}

void ShowController::storeAudioDevice ()
{
    Guard g (lock);
    auto& s = ws.settings;
    const auto setup = deviceManager.getAudioDeviceSetup();
    s.audioDeviceType = deviceManager.getCurrentAudioDeviceType().toStdString();
    s.audioDeviceName = setup.outputDeviceName.toStdString();
    s.sampleRate = setup.sampleRate;
    s.bufferSize = setup.bufferSize;
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        s.deviceOutputs = std::max (1, d->getActiveOutputChannels().countNumberOfSetBits());
        s.deviceInputs = d->getActiveInputChannels().getHighestBit() + 1;
    }
    markDirty();
}

void ShowController::applyPatchesAndStages (bool onlyChanged)
{
    bool audio = false;
    {
        Guard g (lock);
        const auto next = settingsParts (ws);
        const auto changed = [&] (size_t i) { return ! onlyChanged || next[i] != appliedSettings[i]; };
        audio = changed (0);
        if (audio) audioEngine.setPatches (ws.settings.patches);
        if (changed (1))
        {
            videoEngine.setStages (ws.settings.stages);
            if (stageManager != nullptr)
                stageManager->configure (ws.settings.stages);
        }
        if (changed (2)) { dmxEngine.configure (ws.settings.light); previewDmxEngine.configure (ws.settings.light); }
        if (showControl != nullptr && (changed (3) || changed (4)))
            showControl->configure (ws.settings, changed (4)); // nur Netzwerk-Ziele: MIDI bleibt offen
        appliedSettings = next;
    }
    configureSync();
    if (audio) updateExtraDevices (false); // Geräte öffnen kann dauern: außerhalb der Sperre
}

// Audiogerät fort: nicht still auf ein anderes wechseln, sondern warnen und auf die Rückkehr warten
void ShowController::watchDevice ()
{
    const auto wantedType = juce::String::fromUTF8 (deviceWatch.type().c_str());
    const auto wantedName = juce::String::fromUTF8 (deviceWatch.name().c_str());
    juce::AudioIODeviceType* type = nullptr;
    for (auto* t : deviceManager.getAvailableDeviceTypes())
        if (t->getTypeName() == wantedType) type = t;
    const auto ms = juce::Time::getMillisecondCounter();
    const bool rescan = deviceWatch.lost() && ms - lastReopen >= 2000;
    if (rescan && type != nullptr) type->scanForDevices();
    const bool available = wantedName.isEmpty() || (type != nullptr && type->getDeviceNames (false).contains (wantedName));

    auto* d = deviceManager.getCurrentAudioDevice();
    // offen heißt: es ruft auch wirklich ab (ein abgezogenes ASIO-Gerät bleibt sonst „offen“)
    const bool open = d != nullptr && d->isOpen() && juce::Time::getMillisecondCounter() - lastCallbackMs.load() < 1000;
    const auto action = deviceWatch.update (available, open, deviceManager.getCurrentAudioDeviceType().toStdString(),
                                            open ? deviceManager.getAudioDeviceSetup().outputDeviceName.toStdString() : std::string(), choosingDevice);
    if (action == DeviceWatch::Action::Lost)
    {
        lastReopen = ms;
        deviceManager.closeAudioDevice();
        log (tr ("AUDIOGERÄT AUSGEFALLEN: ") + wantedName + tr (" – kein Ton, bis es wieder da ist"));
        showEvent (tr ("Audiogerät ausgefallen"), {}, wantedName);
        if (onDeviceLost) onDeviceLost (wantedName);
    }
    else if (action == DeviceWatch::Action::Restored)
        log (tr ("Audiogerät läuft wieder"));
    else if (action == DeviceWatch::Action::Reopen && rescan)
    {
        lastReopen = ms;
        if (deviceManager.getCurrentAudioDeviceType() != wantedType)
            deviceManager.setCurrentAudioDeviceType (wantedType, true);
        if (ws.settings.audioDeviceName == deviceWatch.name())
            applyAudioDevice();
        else
        {
            auto setup = deviceManager.getAudioDeviceSetup();
            setup.outputDeviceName = wantedName;
            const auto err = deviceManager.setAudioDeviceSetup (setup, true);
            if (err.isNotEmpty()) log (tr ("Audiogerät konnte nicht geöffnet werden: ") + err);
        }
    }
}

bool ShowController::setNetworkPatchEnabled (const std::string& key, bool enabled)
{
    bool found = false, changed = false;
    {
        Guard g (lock);
        for (auto& n : ws.settings.networkPatches)
            if (n.id == key || juce::String::fromUTF8 (n.name.c_str()).equalsIgnoreCase (juce::String::fromUTF8 (key.c_str())))
            {
                found = true;
                changed = changed || n.enabled != enabled;
            }
    }
    if (! changed) return found;
    edit (enabled ? tr ("Netzwerk-Ziel einschalten") : tr ("Netzwerk-Ziel ausschalten"), [key, enabled] (Workspace& w)
    {
        for (auto& n : w.settings.networkPatches)
            if (n.id == key || juce::String::fromUTF8 (n.name.c_str()).equalsIgnoreCase (juce::String::fromUTF8 (key.c_str())))
                n.enabled = enabled;
    });
    applyPatchesAndStages (true);
    log ((enabled ? tr ("Netzwerk-Ziel eingeschaltet: ") : tr ("Netzwerk-Ziel ausgeschaltet: ")) + juce::String::fromUTF8 (key.c_str()));
    return true;
}

void ShowController::updateExtraDevices (bool rebuild)
{
    std::vector<AudioPatch> patches;
    {
        Guard g (lock);
        patches = ws.settings.patches;
    }
    extraDevices->apply (patches, deviceRate > 0.0 ? deviceRate : 48000.0, audioEngine.maxBlockSize(), rebuild);
}

void ShowController::refreshLightLevels (Workspace& w)
{
    // Licht-Befehle neu auswerten (Scheinwerfer-Namen → Kennungen), z. B. nach Änderung des Licht-Patches
    w.forEach ([&w] (Cue& c)
    {
        if (c.type != CueType::Light || c.light.command.empty()) return;
        auto r = parseLightCommand (c.light.command, w.settings.light.fixtures, w.settings.light.groups);
        if (r.ok()) c.light.levels = r.levels;
    });
}

CueId ShowController::mainListId () const
{
    Guard g (lock);
    for (auto& l : ws.lists)
        if (l->type == CueType::CueList) return l->id;
    return ws.lists.empty() ? CueId {} : ws.lists.front()->id;
}

void ShowController::panicCue (const CueId& id)
{
    Guard g (lock);
    cueEngine->panicCue (id, now());
    mirrorCue (id, "panic");
    showEvent (tr ("Cue ausblenden"), id);
}

// ----------------------------------------------------------------- Bearbeiten

void ShowController::markDirty ()
{
    dirty = true;
    ++editCount;
    ++changeCounter; // Workspace-Abgleich: Änderung zum Backup schicken
    lastChangeMs = juce::Time::getMillisecondCounter();
}

void ShowController::edit (const juce::String& label, const std::function<void (Workspace&)>& fn, const void* mergeKey)
{
    {
        Guard g (lock);
        const auto ms = juce::Time::getMillisecondCounter();
        const bool merge = mergeKey != nullptr && mergeKey == lastMergeKey && label == lastEditLabel && ms - lastEditTime < 2000;
        if (! merge)
            undoStack.push (ws.toJson (false), label.toStdString());
        fn (ws);
        cueEngine->rebind (now());
        ws.forEach ([this] (Cue& c)
        {
            if (isMediaCue (c.type) && cueEngine->isActive (c))
                cueEngine->cueEdited (c);
        });
        appHost->preload();
        requestEffectRefresh();
        lastEditLabel = label;
        lastMergeKey = mergeKey;
        lastEditTime = ms;
        markDirty();
    }
    sendSynchronousChangeMessage();
}

bool ShowController::undo ()
{
    {
        Guard g (lock);
        auto s = undoStack.undo (ws.toJson (false));
        if (! s) return false;
        std::string err;
        ws.fromJson (*s, err);
        lastMergeKey = nullptr;
        afterWorkspaceReplaced();
        markDirty();
    }
    sendSynchronousChangeMessage();
    return true;
}

bool ShowController::redo ()
{
    {
        Guard g (lock);
        auto s = undoStack.redo (ws.toJson (false));
        if (! s) return false;
        std::string err;
        ws.fromJson (*s, err);
        lastMergeKey = nullptr;
        afterWorkspaceReplaced();
        markDirty();
    }
    sendSynchronousChangeMessage();
    return true;
}

juce::String ShowController::undoLabel () const { Guard g (lock); return juce::String::fromUTF8 (undoStack.undoLabel().c_str()); }
juce::String ShowController::redoLabel () const { Guard g (lock); return juce::String::fromUTF8 (undoStack.redoLabel().c_str()); }

void ShowController::afterWorkspaceReplaced (bool loaded)
{
    cueEngine->rebind (now());
    applyPatchesAndStages (! loaded); // Rückgängig/Backup-Abgleich: laufende Ausgaben nicht anfassen
    if (loaded)
    {
        // Audiodaten des vorigen Workspaces freigeben
        std::vector<std::string> used;
        ws.forEach ([&used] (Cue& c)
        {
            if (c.type == CueType::Audio) used.push_back (c.audio.file);
            if (c.type == CueType::Video) used.push_back (c.video.file);
        });
        fileCache.retainOnly (used);
    }
    appHost->preload();
    requestEffectRefresh();
}

void ShowController::refreshEffects ()
{
    // Wunschzustand unter Sperre lesen, Plugins außerhalb der Sperre bauen (kann dauern)
    struct Want
    {
        std::vector<EffectSlot> slots;
        int outputs = 2;
    };
    std::map<CueId, Want> want;
    std::map<CueId, std::vector<std::shared_ptr<PluginChain>>> old;
    std::vector<EffectSlot> master;
    std::vector<AudioPatch> patches;
    int deviceOutputs = 2;
    {
        Guard g (lock);
        ws.forEach ([&] (Cue& c)
        {
            if (c.type != CueType::Audio || c.audio.effects.empty()) return;
            const AudioPatch* p = ws.findPatch (c.audio.patch);
            want[c.id] = { c.audio.effects, p != nullptr ? p->cueOutputs : 2 };
        });
        old = appHost->effectPool;
        master = ws.settings.masterEffects;
        patches = ws.settings.patches;
        if (auto* d = deviceManager.getCurrentAudioDevice()) deviceOutputs = std::max (1, d->getActiveOutputChannels().countNumberOfSetBits());
    }
    const double sr = audioEngine.sampleRate();
    const int block = std::max (512, audioEngine.maxBlockSize());
    std::map<CueId, std::vector<std::shared_ptr<PluginChain>>> pool;
    for (auto& [id, w] : want)
    {
        if (auto it = old.find (id); it != old.end() && ! it->second.empty() && it->second.front()->config == w.slots)
        {
            pool[id] = it->second; // unverändert
            continue;
        }
        for (int k = 0; k < 2; ++k) // zwei Ketten: Cue kann überlappend laufen
        {
            std::vector<std::string> errors;
            pool[id].push_back (PluginChain::build (*pluginLibrary, w.slots, sr, block, w.outputs, errors));
            if (k == 0) for (auto& e : errors) log (tr ("Effekt: ") + juce::String::fromUTF8 (e.c_str()));
        }
    }
    {
        Guard g (lock);
        appHost->effectPool = std::move (pool);
    }
    if (master.empty())
    {
        if (masterChain != nullptr) { audioEngine.setMasterEffects (nullptr, deviceOutputs); masterChain.reset(); }
    }
    else if (masterChain == nullptr || masterChain->config != master)
    {
        std::vector<std::string> errors;
        masterChain = PluginChain::build (*pluginLibrary, master, sr, block, deviceOutputs, errors);
        for (auto& e : errors) log (tr ("Ausgangs-Effekt: ") + juce::String::fromUTF8 (e.c_str()));
        audioEngine.setMasterEffects (masterChain, deviceOutputs);
    }

    // Patch-Effekte: unveränderte Ketten behalten (laufen ohne Unterbrechung weiter)
    std::map<std::string, std::shared_ptr<PluginChain>> nextPatch;
    for (auto& p : patches)
    {
        std::shared_ptr<PluginChain> chain;
        if (! p.effects.empty())
        {
            if (auto it = patchChains.find (p.id); it != patchChains.end() && it->second->config == p.effects)
                chain = it->second;
            else
            {
                std::vector<std::string> errors;
                chain = PluginChain::build (*pluginLibrary, p.effects, sr, block, p.cueOutputs, errors);
                for (auto& e : errors) log (tr ("Patch-Effekt: ") + juce::String::fromUTF8 (e.c_str()));
            }
            nextPatch[p.id] = chain;
        }
        audioEngine.setPatchEffects (p.id, chain);
    }
    patchChains = std::move (nextPatch);
}

std::shared_ptr<PluginChain> ShowController::editorChain (const CueId& cue)
{
    if (cue.empty()) return masterChain;
    if (cue.rfind ("patch:", 0) == 0)
    {
        auto it = patchChains.find (cue.substr (6));
        return it != patchChains.end() ? it->second : nullptr;
    }
    Guard g (lock);
    auto it = appHost->effectPool.find (cue);
    return it != appHost->effectPool.end() && ! it->second.empty() ? it->second.front() : nullptr;
}

// ----------------------------------------------------------------- Dateien

void ShowController::newWorkspace ()
{
    {
        Guard g (lock);
        cueEngine->stopAll (now());
        ws = Workspace();
        cueEngine->resetAll (now());
        undoStack.clear();
        dirty = false;
        afterWorkspaceReplaced (true);
    }
    sendSynchronousChangeMessage();
}

juce::File ShowController::templateFolder ()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Vorlagen");
}

bool ShowController::saveTemplate (const juce::String& name, juce::String& error)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) { error = tr ("Bitte einen Namen angeben."); return false; }
    std::string json;
    {
        Guard g (lock);
        const std::string saved = ws.filePath;
        ws.filePath.clear(); // absolute Medienpfade: Vorlagen funktionieren von überall
        json = ws.toJson (true);
        ws.filePath = saved;
    }
    auto f = templateFolder().getChildFile (clean + ".avcs");
    f.getParentDirectory().createDirectory();
    if (! f.replaceWithText (juce::String::fromUTF8 (json.c_str()), false, false, "\n"))
    {
        error = tr ("Vorlage konnte nicht gespeichert werden: ") + f.getFullPathName();
        return false;
    }
    log (tr ("Vorlage gespeichert: ") + f.getFullPathName());
    return true;
}

bool ShowController::open (const juce::File& f, juce::String& error, bool asTemplate)
{
    Workspace loaded (false);
    std::string err;
    if (! loaded.load (f.getFullPathName().toStdString(), err))
    {
        error = juce::String::fromUTF8 (err.c_str());
        return false;
    }
    {
        Guard g (lock);
        cueEngine->stopAll (now());
        ws = std::move (loaded);
        cueEngine->resetAll (now());
        undoStack.clear();
        // Mediendaten aktualisieren (Dateien könnten sich geändert haben)
        ws.forEach ([this] (Cue& c) { appHost->refreshMediaInfo (c); });
        refreshLightLevels (ws);
        dirty = false;
        if (asTemplate)
            ws.filePath.clear(); // als neuer, unbenannter Workspace
        if (ws.settings.lock.isLocked())
            showMode = true;     // geschützte Workspaces öffnen im Show-Modus
        afterWorkspaceReplaced (true);
    }
    applyAudioDevice();
    log ((asTemplate ? tr ("Neu aus Vorlage: ") : tr ("Workspace geöffnet: ")) + f.getFullPathName());
    sendSynchronousChangeMessage();
    return true;
}

bool ShowController::save (juce::String& error)
{
    Guard g (lock);
    if (ws.filePath.empty())
    {
        error = tr ("Der Workspace hat noch keinen Dateinamen.");
        return false;
    }
    return saveAs (currentFile(), error);
}

bool ShowController::saveAs (const juce::File& f, juce::String& error)
{
    // Text unter der Sperre erzeugen, die (womöglich langsame) Dateiarbeit ohne Sperre – GO bleibt währenddessen bedienbar
    std::string text, oldPath;
    std::uint64_t seen = 0;
    const std::string path = f.getFullPathName().toStdString();
    {
        Guard g (lock);
        oldPath = ws.filePath;
        ws.filePath = path;
        text = ws.toJson (true);
        seen = editCount;
    }
    std::string err;
    if (! Workspace::writeFile (path, text, err))
    {
        Guard g (lock);
        ws.filePath = oldPath;
        error = juce::String::fromUTF8 (err.c_str());
        return false;
    }
    {
        Guard g (lock);
        if (editCount == seen) dirty = false; // zwischenzeitliche Änderungen bleiben „ungespeichert“
    }
    autosaveFile().deleteFile();
    log (tr ("Gespeichert: ") + f.getFullPathName());
    sendSynchronousChangeMessage();
    return true;
}

juce::File ShowController::currentFile () const
{
    Guard g (lock);
    return ws.filePath.empty() ? juce::File() : juce::File (juce::String::fromUTF8 (ws.filePath.c_str()));
}

juce::File ShowController::autosaveFile () const
{
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Autosave");
    const auto f = currentFile();
    return dir.getChildFile ((f == juce::File() ? juce::String ("Unbenannt") : f.getFileNameWithoutExtension()) + ".avcs");
}

juce::String ShowController::title () const
{
    const auto f = currentFile();
    return (f == juce::File() ? tr ("Unbenannt") : f.getFileNameWithoutExtension()) + (dirty ? " *" : "");
}

void ShowController::timerCallback ()
{
    lastUiMs.store (juce::Time::getMillisecondCounter());
    checkWallClock();
    updateSession();
    publishSync();
    updateBackupState();
    checkAnnouncements();
    watchDevice();
    if (stageManager != nullptr && stageManager->checkDisplays())
        log (tr ("Bildschirme haben sich geändert: Video-Ausgabe neu aufgebaut"));
    if (showControl != nullptr)
    {
        showControl->tick();
        const auto bs = backupStateValue.load();
        const bool standby = bs == BackupState::Standby;
        dmxEngine.outputSuspended.store (showControl->overrides.dmx.load() || standby);
    }
    const auto ms = juce::Time::getMillisecondCounter();
    if (dirty && ms - lastAutosave > 30000)
    {
        lastAutosave = ms;
        std::string json;
        {
            Guard g (lock);
            const std::string saved = ws.filePath;
            ws.filePath.clear(); // absolute Pfade, damit die Sicherung von überall geöffnet werden kann
            json = ws.toJson (true);
            ws.filePath = saved;
        }
        const auto f = autosaveFile();
        f.getParentDirectory().createDirectory();
        if (! f.replaceWithText (juce::String::fromUTF8 (json.c_str()), false, false, "\n"))
            log (tr ("Automatische Sicherung fehlgeschlagen: ") + f.getFullPathName());
    }
}

// ----------------------------------------------------------------- Bedienung

void ShowController::go (const CueId& listId)
{
    Guard g (lock);
    const CueId ph = cueEngine->playhead (listId);
    if (recording && ! ph.empty()) recorded.push_back ({ ph, now() });
    if (const Cue* c = ws.find (ph); c != nullptr && showControl != nullptr)
        showControl->broadcastGo (c->number);
    if (! ph.empty())
    {
        juce::String why;
        if (const Cue* c = ws.find (ph); c != nullptr && isMediaCue (c->type)) why = juce::String::fromUTF8 (appHost->brokenReason (*c).c_str());
        showEvent ("GO", ph, why);
        // Backup: erst denselben Playhead setzen, dann GO in derselben Liste
        mirror ("/playhead \"" + juce::String (ph) + "\"");
        mirror (listId == mainListId() ? juce::String ("/go") : "/cue_id/" + juce::String (listId) + "/start");
    }
    cueEngine->go (listId, now());
}

void ShowController::revertFade (const CueId& fadeId)
{
    Guard g (lock);
    cueEngine->revertFade (fadeId, now());
}

void ShowController::startRecording ()
{
    Guard g (lock);
    recorded.clear();
    recording = true;
    log (tr ("Aufnahme der Cue-Folge gestartet"));
}

std::vector<ShowController::RecordedStart> ShowController::stopRecording ()
{
    Guard g (lock);
    recording = false;
    log (tr ("Aufnahme der Cue-Folge beendet: ") + juce::String ((int) recorded.size()) + tr (" Starts"));
    return std::exchange (recorded, {});
}

bool ShowController::applyMacro (const std::string& macroId)
{
    Macro m;
    {
        Guard g (lock);
        const Macro* found = findMacro (ws, macroId);
        if (found == nullptr)
        {
            log (tr ("Macro nicht gefunden – nichts geändert"));
            return false;
        }
        m = *found;
    }
    int changed = 0;
    edit (tr ("Macro „") + juce::String::fromUTF8 (m.name.c_str()) + tr ("“ anwenden"), [&] (Workspace& w) { changed = avc::applyMacro (w, m); });
    {
        Guard g (lock);
        for (auto& l : ws.lists) cueEngine->skipDisarmedPlayhead (l->id);
    }
    log (tr ("Macro „") + juce::String::fromUTF8 (m.name.c_str()) + tr ("“ angewendet: ") + juce::String (changed) + tr (" Cues geändert"));
    return true;
}

void ShowController::checkWallClock ()
{
    const auto t = juce::Time::getCurrentTime();
    const double secs = t.getHours() * 3600.0 + t.getMinutes() * 60.0 + t.getSeconds() + t.getMilliseconds() / 1000.0;
    const int weekday = (t.getDayOfWeek() + 6) % 7; // 0 = Montag
    if (lastWallClock < 0.0) { lastWallClock = secs; return; }
    std::vector<CueId> due;
    struct Show { std::string name; CueId cue; std::string macro; };
    std::vector<Show> shows; // Spielplan: Name, Cue (leer = GO in der Hauptliste), Macro des Tages
    std::vector<std::string> skippedNames; // abgesagte Starts („Heute nicht starten“)
    const DayKey today = makeDay (t.getYear(), t.getMonth() + 1, t.getDayOfMonth());
    {
        Guard g (lock);
        ws.forEach ([&] (Cue& c) { if (wallClockDue (c, lastWallClock, secs, weekday)) due.push_back (c.id); });
        for (auto& e : ws.settings.schedule)
            if (const auto day = e.dueDay (today, lastWallClock, secs))
            {
                if (skippedStarts.count ({ e.id, *day }) > 0) { skippedNames.push_back (e.name); continue; }
                shows.push_back ({ e.name, (e.cue.empty() || ws.find (e.cue) == nullptr) ? CueId {} : CueId (e.cue), e.macroFor (*day) });
            }
        // abgesagte Starts vergangener Tage vergessen
        for (auto it = skippedStarts.begin(); it != skippedStarts.end();)
            it = it->second < addDays (today, -1) ? skippedStarts.erase (it) : std::next (it);
    }
    lastWallClock = secs;
    for (auto& n : skippedNames)
        log (tr ("Spielplan: Start „") + juce::String::fromUTF8 (n.c_str()) + tr ("“ übersprungen (Heute nicht starten)"));
    SourceScope src ("Uhrzeit");
    for (auto& id : due)
    {
        log (tr ("Uhrzeit-Auslöser: ") + juce::String::fromUTF8 (id.c_str()));
        startCue (id);
    }
    // Ein Backup im Bereitschaftsbetrieb folgt dem Hauptrechner und startet nicht selbst
    if (! shows.empty() && backupStateValue.load() == BackupState::Standby)
    {
        log (tr ("Spielplan: Start übersprungen (Backup in Bereitschaft)"));
        return;
    }
    SourceScope plan ("Spielplan");
    for (auto& show : shows)
    {
        if (! show.macro.empty()) applyMacro (show.macro); // erst festlegen, was heute gespielt wird
        log (tr ("Spielplan: ") + (show.name.empty() ? tr ("Showstart") : juce::String::fromUTF8 (show.name.c_str()))
             + (show.cue.empty() ? tr (" – GO") : tr (" – Cue starten")));
        if (show.cue.empty()) go (mainListId());
        else startCue (show.cue);
    }
}

std::optional<ShowController::UpcomingShow> ShowController::upcomingShow ()
{
    const auto t = juce::Time::getCurrentTime();
    const double secs = t.getHours() * 3600.0 + t.getMinutes() * 60.0 + t.getSeconds() + t.getMilliseconds() / 1000.0;
    const DayKey today = makeDay (t.getYear(), t.getMonth() + 1, t.getDayOfMonth());
    Guard g (lock);
    const int warn = ws.settings.scheduleWarnMinutes;
    if (warn <= 0) return std::nullopt;
    std::optional<UpcomingShow> best;
    for (auto& e : ws.settings.schedule)
    {
        DayKey day = 0;
        const auto left = e.secondsUntil (today, secs, warn * 60.0, &day);
        if (! left || (best && best->secondsLeft <= *left)) continue;
        UpcomingShow u;
        u.entryId = e.id;
        u.name = e.name;
        u.macro = e.macroFor (day);
        if (! u.macro.empty())
            if (const Macro* m = findMacro (ws, u.macro)) u.macroName = m->name;
        u.day = day;
        u.time = e.time;
        u.secondsLeft = *left;
        u.skipped = skippedStarts.count ({ e.id, day }) > 0;
        best = u;
    }
    return best;
}

void ShowController::setStartSkipped (const std::string& entryId, DayKey day, bool skipped)
{
    juce::String name;
    {
        Guard g (lock);
        if (skipped) skippedStarts.insert ({ entryId, day });
        else skippedStarts.erase ({ entryId, day });
        for (auto& e : ws.settings.schedule)
            if (e.id == entryId) name = juce::String::fromUTF8 (e.name.c_str());
    }
    log (tr ("Spielplan: Start „") + name + (skipped ? tr ("“ für heute abgesagt") : tr ("“ wieder eingeschaltet")));
}

SessionState ShowController::captureSession ()
{
    Guard g (lock);
    SessionState s;
    s.workspace = ws.filePath;
    s.workspaceName = currentFile().getFileNameWithoutExtension().toStdString();
    s.savedAt = juce::Time::currentTimeMillis() / 1000;
    for (auto& l : ws.lists)
        if (const CueId ph = cueEngine->playhead (l->id); ! ph.empty()) s.playheads[l->id] = ph;
    std::set<CueId> listIds;
    for (auto& l : ws.lists) listIds.insert (l->id);
    ws.forEach ([&] (Cue& c)
    {
        if (listIds.count (c.id) == 0 && cueEngine->isActive (c)) s.running.push_back (c.number + " " + c.name);
    });
    for (auto& [id, day] : skippedStarts) s.skippedStarts.emplace_back (id, day);
    return s;
}

void ShowController::applySession (const SessionState& s)
{
    Guard g (lock);
    for (auto& [list, cue] : s.playheads)
        if (ws.find (list) != nullptr && ws.find (cue) != nullptr) cueEngine->setPlayhead (list, cue);
    const auto t = juce::Time::getCurrentTime();
    const DayKey today = makeDay (t.getYear(), t.getMonth() + 1, t.getDayOfMonth());
    for (auto& [id, day] : s.skippedStarts)
        if (day >= today) skippedStarts.insert ({ id, day });
}

void ShowController::updateSession ()
{
    if (! trackSession) return;
    const auto ms = juce::Time::getMillisecondCounter();
    auto s = captureSession();
    if (! (s == lastSession) || ms - lastSessionWrite > 5000)
    {
        lastSession = s;
        lastSessionWrite = ms;
        crash::writeSession (s);
    }
    if (ms - lastCrashContext > 1000) // Text für den Absturzbericht auffrischen
    {
        lastCrashContext = ms;
        juce::String recent;
        const auto lines = logLines();
        for (size_t i = lines.size() > 30 ? lines.size() - 30 : 0; i < lines.size(); ++i)
            recent << lines[i].time.formatted ("%H:%M:%S") << "  " << lines[i].text << "\n";
        crash::setContext (juce::String::fromUTF8 (s.toJson().c_str()), recent);
    }
}

void ShowController::panic ()
{
    Guard g (lock);
    cueEngine->panic (now());
    stopAudition();
    if (showControl != nullptr) showControl->broadcastAllOff();
    mirror ("/panic");
    showEvent (tr ("STOP (alles ausblenden)"), {});
}

void ShowController::stopAll ()
{
    Guard g (lock);
    cueEngine->stopAll (now());
    stopAudition();
    if (showControl != nullptr) showControl->broadcastAllOff();
    mirror ("/hardStop");
    showEvent (tr ("Sofort stoppen"), {});
}

void ShowController::pauseAll ()
{
    Guard g (lock);
    cueEngine->pauseAll (now());
    mirror ("/pause");
    showEvent (tr ("Alles pausieren"), {});
}

void ShowController::resumeAll ()
{
    Guard g (lock);
    cueEngine->resumeAll (now());
    mirror ("/resume");
    showEvent (tr ("Alles fortsetzen"), {});
}

void ShowController::startCue (const CueId& id)
{
    Guard g (lock);
    if (recording) recorded.push_back ({ id, now() });
    cueEngine->startCue (id, now());
    mirrorCue (id, "start");
    juce::String why;
    if (const Cue* c = ws.find (id); c != nullptr && isMediaCue (c->type)) why = juce::String::fromUTF8 (appHost->brokenReason (*c).c_str());
    showEvent (tr ("Cue starten"), id, why);
}

void ShowController::stopCue (const CueId& id)
{
    Guard g (lock);
    cueEngine->stopCue (id, now());
    mirrorCue (id, "stop");
    showEvent (tr ("Cue stoppen"), id);
}

void ShowController::rehearseFrom (const CueId& id)
{
    Guard g (lock);
    const Cue* cue = ws.find (id);
    const Cue* list = cue != nullptr ? ws.listOf (cue) : nullptr;
    if (cue == nullptr || list == nullptr) return;
    const auto plan = rehearsalPlan (ws, id);
    const double t = now();
    cueEngine->stopAll (t);
    stopAudition();
    dmxEngine.blackout (t, 0.0); // Licht von null aus aufbauen, wie „Gehe zu Cue“ am Lichtpult
    for (auto& step : plan)
    {
        if (step.loadAt >= 0.0) cueEngine->loadCue (step.cue, step.loadAt);
        cueEngine->startCueWithoutContinue (step.cue, t); // Folge-Cues nicht erneut auslösen
    }
    cueEngine->setPlayhead (list->id, id);
    mirror ("/playhead \"" + juce::String (id) + "\"");
    showEvent (tr ("Proben ab hier"), id);
    log (tr ("Proben ab Cue ") + juce::String::fromUTF8 ((cue->number.empty() ? cue->displayName() : cue->number).c_str()) + ": "
         + juce::String ((int) plan.size()) + tr (" Cues nachgezogen"));
}

void ShowController::jumpToSlice (const CueId& id, int slice, bool relative)
{
    Guard g (lock);
    cueEngine->jumpToSlice (id, slice, relative, now());
    if (relative && (slice == 1 || slice == -1)) mirrorCue (id, slice > 0 ? "nextSlice" : "previousSlice");
}

void ShowController::mirror (const juce::String& text)
{
    if (showControl != nullptr) showControl->mirror (text.toStdString());
}

void ShowController::mirrorCue (const CueId& id, const char* action)
{
    mirror ("/cue_id/" + juce::String (id) + "/" + action);
}

void ShowController::pauseOrResumeCue (const CueId& id)
{
    Guard g (lock);
    Cue* c = ws.find (id);
    if (c == nullptr) return;
    if (cueEngine->status (*c, now()) == CueStatus::Paused)
        cueEngine->resumeCue (id, now());
    else
        cueEngine->pauseCue (id, now());
    mirrorCue (id, "togglePause");
    showEvent (tr ("Cue Pause/Weiter"), id);
}

void ShowController::loadCue (const CueId& id, double time)
{
    Guard g (lock);
    cueEngine->loadCue (id, time);
    mirror ("/cue_id/" + juce::String (id) + "/loadAt " + juce::String (time, 3));
}

void ShowController::audition (const CueId& id)
{
    Guard g (lock);
    stopAudition();
    Cue* c = ws.find (id);
    if (c == nullptr) return;
    const bool isVideo = c->type == CueType::Video || c->type == CueType::Text || c->type == CueType::Camera;
    if (c->type != CueType::Audio && c->type != CueType::Light && ! isVideo) return;
    static InstanceId counter = 0;
    auditionId = (InstanceId) 1 << 62 | ++counter;
    auditionKind = isVideo ? CueType::Video : c->type;
    appHost->audition (auditionId, *c, now());
}

void ShowController::stopAudition ()
{
    if (auditionId != 0)
    {
        audioEngine.stop (auditionId, now());
        if (auditionKind == CueType::Video) videoEngine.stop (auditionId, now());
        if (auditionKind == CueType::Light)
        {
            previewDmxEngine.stop (auditionId, now());
            previewDmxEngine.blackout (now(), 0.0);
        }
    }
    auditionId = 0;
}

void ShowController::addMediaFiles (const juce::StringArray& paths, Cue* insertAfter, Cue* list)
{
    const juce::StringArray audioExt { "wav", "wave", "aif", "aiff", "flac", "mp3", "ogg", "m4a", "aac", "caf", "w64" };
    const juce::StringArray videoExt { "mov", "mp4", "m4v", "avi", "mkv", "mxf", "mpg", "mpeg", "webm", "png", "jpg", "jpeg", "bmp", "tif", "tiff", "gif" };
    const CueId afterId = insertAfter != nullptr ? insertAfter->id : CueId {};
    const CueId listId = list != nullptr ? list->id : CueId {};
    // Ordner aufklappen: enthaltene Dateien nach Namen sortiert (höchstens kMaxDrop, damit nichts hängt)
    constexpr int kMaxDrop = 500;
    juce::StringArray expanded;
    for (auto& p : paths)
    {
        const juce::File f (p);
        if (f.isDirectory())
        {
            auto inside = f.findChildFiles (juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no);
            std::sort (inside.begin(), inside.end(), [] (const juce::File& a, const juce::File& b)
                       { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
            for (auto& c : inside)
            {
                const auto ext = c.getFileExtension().trimCharactersAtStart (".").toLowerCase();
                if (audioExt.contains (ext) || videoExt.contains (ext) || ext == "mid" || ext == "midi" || ext == "smf")
                    expanded.add (c.getFullPathName());
            }
        }
        else
            expanded.add (p);
    }
    if (expanded.size() > kMaxDrop)
    {
        log (tr ("Dateien hinzufügen: nur die ersten ") + juce::String (kMaxDrop) + tr (" von ") + juce::String (expanded.size()) + tr (" Dateien übernommen"));
        expanded.removeRange (kMaxDrop, expanded.size());
    }
    if (expanded.isEmpty()) return;
    edit (tr ("Dateien hinzufügen"), [&] (Workspace& w)
    {
        Cue* after = w.find (afterId);
        Cue* parent = after != nullptr ? after->parent : w.find (listId);
        if (parent == nullptr && ! w.lists.empty()) parent = w.lists.front().get();
        if (parent == nullptr) return;
        int index = after != nullptr ? after->indexInParent() + 1 : (int) parent->children.size();
        Cue* prev = after;
        for (auto& p : expanded)
        {
            const juce::File f (p);
            const auto ext = f.getFileExtension().trimCharactersAtStart (".").toLowerCase();
            CueType type;
            if (audioExt.contains (ext)) type = CueType::Audio;
            else if (videoExt.contains (ext)) type = CueType::Video;
            else if (ext == "mid" || ext == "midi" || ext == "smf") type = CueType::MidiFile;
            else continue;
            auto c = w.makeFromTemplate (type);
            c->number = w.nextNumber (prev);
            if (type == CueType::Audio)
            {
                c->audio.file = p.toStdString();
                if (! w.settings.patches.empty()) c->audio.patch = w.settings.patches.front().id;
            }
            else if (type == CueType::MidiFile)
                c->midiFile.file = p.toStdString();
            else
            {
                c->video.file = p.toStdString();
                if (! w.settings.stages.empty()) c->video.stage = w.settings.stages.front().id;
                if (! w.settings.patches.empty()) c->video.patch = w.settings.patches.front().id;
            }
            appHost->refreshMediaInfo (*c);
            prev = parent->addChild (std::move (c), index++);
        }
    });
}

// ----------------------------------------------------------------- Protokoll

// ===================================================================== Workspace-Abgleich

void ShowController::configureSync ()
{
    ControlSettings c;
    {
        Guard g (lock);
        c = ws.settings.control;
    }
    // Senden: Hauptrechner mit eingeschalteter Backup-Spiegelung; Ziel ist der OSC-Port des Backups + 1
    const bool send = c.backupEnabled && c.backupSync && ! c.backupReceive && ! c.backupHost.empty();
    if (send && syncSender == nullptr)
    {
        syncSender = std::make_unique<WorkspaceSender>();
        syncSender->log = [this] (const juce::String& t) { log (t); };
        syncedCounter = 0; // ganzen Stand schicken
    }
    if (syncSender != nullptr)
        syncSender->setTarget (send ? c.backupHost : std::string(), send ? c.backupPort + 1 : 0);
    // Empfangen: dieser Rechner ist Backup; lauscht auf dem eigenen OSC-Port + 1
    const int port = c.backupReceive ? c.oscPort + 1 : 0;
    if (port > 0 && syncReceiver == nullptr)
    {
        syncReceiver = std::make_unique<WorkspaceReceiver>();
        syncReceiver->log = [this] (const juce::String& t) { log (t); };
        syncReceiver->onWorkspace = [this, alive = std::weak_ptr<bool> (alive)] (std::string json)
        {
            juce::MessageManager::callAsync ([this, alive, json = std::move (json)]
            {
                if (auto a = alive.lock(); a == nullptr || ! *a) return;
                juce::String error;
                if (! applyRemoteWorkspace (json, error))
                    log (tr ("Workspace vom Hauptrechner nicht übernommen: ") + error);
            });
        };
    }
    if (syncReceiver != nullptr)
        syncReceiver->listen (port);
}

void ShowController::publishSync ()
{
    if (syncSender == nullptr || syncedCounter == changeCounter) return;
    // kurz warten, bis eine Folge von Änderungen (Tippen, Ziehen) zur Ruhe kommt
    if (juce::Time::getMillisecondCounter() - lastChangeMs < 300 && syncedCounter != 0) return;
    std::string json;
    {
        Guard g (lock);
        json = ws.toJson (false);
    }
    syncedCounter = changeCounter;
    syncSender->publish (std::move (json));
}

bool ShowController::applyRemoteWorkspace (const std::string& json, juce::String& error)
{
    Workspace received (false);
    // Medienpfade kommen relativ zum Workspace-Ordner des Hauptrechners: auf dem Backup relativ zum eigenen
    // Workspace auflösen (gleiche Ordnerstruktur auf beiden Rechnern)
    {
        Guard g (lock);
        received.filePath = ws.filePath;
    }
    if (received.filePath.empty())
        log (tr ("Workspace-Abgleich: Backup-Workspace bitte zuerst speichern – sonst lassen sich relative Medienpfade nicht auflösen"));
    std::string err;
    if (! received.fromJson (json, err))
    {
        error = juce::String::fromUTF8 (err.c_str());
        return false;
    }
    {
        Guard g (lock);
        received.settings.control.keepBackupRole (ws.settings.control);
        received.settings.control.oscPort = ws.settings.control.oscPort; // Empfangsport bleibt
        received.filePath = ws.filePath;
        undoStack.push (ws.toJson (false), tr ("Workspace vom Hauptrechner").toStdString());
        ws = std::move (received);
        ws.forEach ([this] (Cue& c) { appHost->refreshMediaInfo (c); });
        refreshLightLevels (ws);
        afterWorkspaceReplaced(); // laufende Cues laufen weiter
        ws.forEach ([this] (Cue& c)
        {
            if (isMediaCue (c.type) && cueEngine->isActive (c))
                cueEngine->cueEdited (c);
        });
        dirty = true;
        ++editCount;
    }
    // Backup sichert den Stand sofort in seine eigene Datei (überlebt einen Neustart)
    juce::String saveError;
    if (! currentFile().getFullPathName().isEmpty())
        save (saveError);
    log (tr ("Workspace vom Hauptrechner übernommen"));
    sendSynchronousChangeMessage();
    return true;
}

// ===================================================================== Talkback-Ansagen

void ShowController::checkAnnouncements ()
{
    std::string text, patch;
    {
        Guard g (lock);
        const CueId ph = cueEngine->playhead (mainListId());
        if (ph == lastStandby) return;
        lastStandby = ph;
        if (! standbySeen) { standbySeen = true; return; } // nicht schon beim Öffnen sprechen
        patch = ws.settings.talkbackPatch;
        if (const Cue* c = ws.find (ph)) text = c->announce;
        if (patch.empty() || ws.findPatch (patch) == nullptr) return;
    }
    if (text.empty()) return;
    log (tr ("Ansage: ") + juce::String::fromUTF8 (text.c_str()));
    {
        std::lock_guard<std::mutex> sl (speechLock);
        if (auto it = speechCache.find (text); it != speechCache.end()) { playAnnouncement (it->second); return; }
    }
    // Synthese im Hintergrund (dauert einen Moment), dann im Nachrichtenthread abspielen
    juce::Thread::launch ([this, text, a = std::weak_ptr<bool> (alive)]
    {
        bool spoken = false;
        std::string err;
        auto data = synthesizeAnnouncement (juce::String::fromUTF8 (text.c_str()), spoken, err);
        juce::MessageManager::callAsync ([this, text, data, spoken, err, a]
        {
            if (auto p = a.lock(); p == nullptr || ! *p) return;
            if (! spoken && ! err.empty()) log (juce::String::fromUTF8 (err.c_str()));
            {
                std::lock_guard<std::mutex> sl (speechLock);
                speechCache[text] = data;
            }
            playAnnouncement (data);
        });
    });
}

void ShowController::playAnnouncement (media::AudioDataPtr data)
{
    Guard g (lock);
    if (data == nullptr || ws.findPatch (ws.settings.talkbackPatch) == nullptr) return;
    static InstanceId counter = 0;
    media::VoiceSetup s;
    s.data = data;
    s.patch = ws.settings.talkbackPatch;
    s.timing.fileDuration = data->duration();
    audioEngine.start ((InstanceId) 3 << 61 | ++counter, s, now(), 0.0);
}

// ===================================================================== Backup-Übernahme

void ShowController::backupHeartbeat ()
{
    lastHeartbeatMs.store (juce::Time::getMillisecondCounter());
}

void ShowController::backupBackToStandby ()
{
    if (backupStateValue.load() == BackupState::Active)
    {
        backupStateValue.store (BackupState::WaitingForPrimary);
        log (tr ("Backup zurück in Bereitschaft"));
        updateBackupState();
    }
}

void ShowController::updateBackupState ()
{
    ControlSettings c;
    {
        Guard g (lock);
        c = ws.settings.control;
    }
    const auto ms = juce::Time::getMillisecondCounter();
    // Backup: Zustand aus den Lebenszeichen ableiten
    auto state = backupStateValue.load();
    if (! c.backupReceive || ! c.backupTakeover)
        state = BackupState::Off;
    else
    {
        const auto last = lastHeartbeatMs.load();
        const bool fresh = last != 0 && ms - last < (juce::uint32) (c.backupTimeout * 1000.0);
        if (state == BackupState::Off) state = BackupState::WaitingForPrimary;
        if (state == BackupState::WaitingForPrimary && fresh) state = BackupState::Standby;
        else if (state == BackupState::Standby && ! fresh)
        {
            state = BackupState::Active;
            log (tr ("BACKUP ÜBERNIMMT: kein Lebenszeichen vom Hauptrechner seit ") + juce::String (c.backupTimeout, 1) + " s");
            SourceScope src ("Backup-Automatik");
            showEvent (tr ("Backup übernimmt"), {}, tr ("Hauptrechner ausgefallen"));
            if (onBackupTakeover) juce::MessageManager::callAsync ([this, a = std::weak_ptr<bool> (alive)] { if (auto p = a.lock(); p && *p && onBackupTakeover) onBackupTakeover(); });
        }
    }
    backupStateValue.store (state);
    // stumm nur, solange der Hauptrechner nachweislich läuft; ohne Lebenszeichen bleibt der Backup hörbar
    // (fällt der Hauptrechner vor dem Start des Backups aus, darf der Backup nicht schweigen)
    audioEngine.outputMuted.store (state == BackupState::Standby);
}

// ===================================================================== Show-Protokoll

thread_local const char* ShowController::currentSource = nullptr;

juce::File ShowController::showLogFolder () const
{
    const auto f = currentFile();
    return (f == juce::File() ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio")
                              : f.getParentDirectory()).getChildFile ("Show-Protokolle");
}

juce::File ShowController::showLogFile () const
{
    const auto name = currentFile() == juce::File() ? juce::String ("Ohne Namen") : currentFile().getFileNameWithoutExtension();
    return showLogFolder().getChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d ") + name + ".csv");
}

void ShowController::showEvent (const juce::String& what, const CueId& cue, const juce::String& error)
{
    juce::String number, name;
    {
        Guard g (lock);
        if (const Cue* c = cue.empty() ? nullptr : ws.find (cue))
        {
            number = juce::String::fromUTF8 (c->number.c_str());
            name = juce::String::fromUTF8 (c->displayName().c_str());
        }
    }
    auto csv = [] (juce::String t) { return t.containsAnyOf (";\"\n") ? "\"" + t.replace ("\"", "\"\"").replace ("\n", " ") + "\"" : t; };
    const auto now = juce::Time::getCurrentTime();
    const juce::String source = currentSource != nullptr ? juce::String::fromUTF8 (currentSource) : tr ("Bedienung");
    const auto line = now.formatted ("%H:%M:%S.") + juce::String (now.getMilliseconds()).paddedLeft ('0', 3) + ";" + csv (what) + ";"
                      + csv (number) + ";" + csv (name) + ";" + csv (source) + ";" + csv (error) + "\r\n";
    writer->post ([file = showLogFile(), line]
    {
        if (! file.existsAsFile())
        {
            file.getParentDirectory().createDirectory();
            // UTF-8 mit BOM und Semikolon: öffnet direkt in Excel
            file.replaceWithText (juce::String::fromUTF8 ("\xef\xbb\xbf") + "Uhrzeit;Ereignis;Nr.;Cue;Quelle;Fehler\r\n", false, false, nullptr);
        }
        juce::FileOutputStream out (file);
        if (out.openedOk()) out.writeText (line, false, false, nullptr);
    });
    if (error.isNotEmpty()) log (tr ("Show-Protokoll: ") + what + " " + number + " – " + error);
}

void ShowController::log (const juce::String& text)
{
    {
        std::lock_guard<std::mutex> g (logLock);
        logs.push_back ({ juce::Time::getCurrentTime(), text });
        while (logs.size() > 500)
            logs.pop_front();
    }
    if (fileLogger != nullptr && writer != nullptr)
        writer->post ([l = fileLogger.get(), text] { l->logMessage (text); });
}

std::vector<ShowController::LogLine> ShowController::logLines () const
{
    std::lock_guard<std::mutex> g (logLock);
    return { logs.begin(), logs.end() };
}
} // namespace avc::app
