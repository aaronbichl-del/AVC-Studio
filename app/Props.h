// AVC Studio – kleine Bausteine für den Inspector (beschriftete Eingabefelder mit Bindung an Cues)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Theme.h"

#include <functional>
#include <memory>
#include <vector>

namespace avc::ui
{
// Eine Zeile: Beschriftung + Editor
class PropRow : public juce::Component
{
public:
    PropRow (const juce::String& labelText, int prefHeight = 32) : height (prefHeight)
    {
        label.setText (labelText, juce::dontSendNotification);
        label.setFont (uiFont (14.0f));
        label.setColour (juce::Label::textColourId, colours::textDim);
        label.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (label);
    }
    virtual void reload () {}
    virtual void setEditable (bool) {}
    virtual void flush () {} // offene Eingabe sofort übernehmen (vor einem Neuaufbau)
    int preferredHeight () const { return height; }
    void resized () override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromLeft (labelWidth).withHeight (std::min (r.getHeight(), 32)));
        layoutEditor (r.withTrimmedLeft (8));
    }
    int labelWidth = 120;

protected:
    virtual void layoutEditor (juce::Rectangle<int>) {}
    juce::Label label;
    int height;
};

// Textfeld mit freier Umwandlung (Text ↔ Wert)
class TextProp : public PropRow
{
public:
    using Getter = std::function<juce::String()>;
    using Setter = std::function<bool (const juce::String&)>; // false = ungültig

    TextProp (const juce::String& l, Getter g, Setter s, bool multiLine = false)
        : PropRow (l, multiLine ? 92 : 32), get (std::move (g)), set (std::move (s))
    {
        editor.setFont (uiFont (15.0f));
        editor.setIndents (8, 5);
        editor.setMultiLine (multiLine, true);
        editor.setReturnKeyStartsNewLine (multiLine);
        editor.setSelectAllWhenFocused (! multiLine);
        editor.onReturnKey = [this]
        {
            juce::Component::SafePointer<juce::TextEditor> safe (&editor);
            commit();
            if (safe != nullptr) returnFocusToMain (*safe);
        };
        editor.onFocusLost = [this] { commit(); };
        editor.onEscapeKey = [this] { typed = false; returnFocusToMain (editor); reload(); };
        editor.onTextChange = [this] { typed = true; };
        addAndMakeVisible (editor);
    }
    void reload () override
    {
        if (! editor.hasKeyboardFocus (true))
            editor.setText (get(), false);
    }
    void setEditable (bool e) override { editor.setReadOnly (! e); if (resetButton) resetButton->setEnabled (e); }
    void flush () override { if (typed) commit(); }
    // Knopf neben dem Feld, der den Wert mit einem Klick auf einen festen Text (z. B. „∞“) zurücksetzt
    TextProp& withReset (const juce::String& caption, const juce::String& text, const juce::String& tip)
    {
        resetButton = std::make_unique<juce::TextButton> (caption);
        resetButton->setTooltip (tip);
        resetButton->onClick = [this, text]
        {
            typed = false;
            editor.setText (text, false);
            commit();
        };
        addAndMakeVisible (*resetButton);
        resized();
        return *this;
    }
    juce::TextEditor editor;

private:
    void layoutEditor (juce::Rectangle<int> r) override
    {
        if (resetButton != nullptr)
        {
            resetButton->setBounds (r.removeFromRight (56).reduced (0, 2));
            r.removeFromRight (4);
        }
        editor.setBounds (r.reduced (0, 2));
    }
    void commit ()
    {
        typed = false;
        const auto t = editor.getText();
        if (t == get()) return;
        if (! set (t))
        {
            editor.setColour (juce::TextEditor::outlineColourId, colours::broken);
            juce::Timer::callAfterDelay (900, [safe = juce::Component::SafePointer<TextProp> (this)]
            {
                if (safe) { safe->editor.setColour (juce::TextEditor::outlineColourId, colours::outline); safe->reload(); }
            });
            return;
        }
        reload();
    }
    Getter get;
    Setter set;
    bool typed = false; // seit der letzten Übernahme getippt
    std::unique_ptr<juce::TextButton> resetButton;
};

class ChoiceProp : public PropRow
{
public:
    ChoiceProp (const juce::String& l, juce::StringArray items, std::function<int()> g, std::function<void (int)> s)
        : PropRow (l), get (std::move (g)), set (std::move (s))
    {
        box.addItemList (items, 1);
        box.onChange = [this]
        {
            if (loading) return;
            const int idx = box.getSelectedItemIndex();
            if (idx >= 0 && idx != get()) set (idx);
        };
        addAndMakeVisible (box);
    }
    void setItems (const juce::StringArray& items)
    {
        loading = true;
        box.clear (juce::dontSendNotification);
        box.addItemList (items, 1);
        loading = false;
        reload();
    }
    void reload () override
    {
        loading = true;
        box.setSelectedItemIndex (get(), juce::dontSendNotification);
        loading = false;
    }
    void setEditable (bool e) override { box.setEnabled (e); }
    juce::ComboBox box;

private:
    void layoutEditor (juce::Rectangle<int> r) override { box.setBounds (r.reduced (0, 2)); }
    std::function<int()> get;
    std::function<void (int)> set;
    bool loading = false;
};

class BoolProp : public PropRow
{
public:
    BoolProp (const juce::String& l, const juce::String& text, std::function<bool()> g, std::function<void (bool)> s)
        : PropRow (l), get (std::move (g)), set (std::move (s))
    {
        toggle.setButtonText (text);
        toggle.onClick = [this] { if (toggle.getToggleState() != get()) set (toggle.getToggleState()); };
        addAndMakeVisible (toggle);
    }
    void reload () override { toggle.setToggleState (get(), juce::dontSendNotification); }
    void setEditable (bool e) override { toggle.setEnabled (e); }
    juce::ToggleButton toggle;

private:
    void layoutEditor (juce::Rectangle<int> r) override { toggle.setBounds (r); }
    std::function<bool()> get;
    std::function<void (bool)> set;
};

// Zeile mit beliebigem Inhalt (z. B. Knöpfe)
class CustomProp : public PropRow
{
public:
    CustomProp (const juce::String& l, std::unique_ptr<juce::Component> c, int h = 28, std::function<void()> onReload = {})
        : PropRow (l, h), content (std::move (c)), reloader (std::move (onReload))
    {
        addAndMakeVisible (*content);
    }
    void reload () override { if (reloader) reloader(); }
    void setEditable (bool e) override { content->setEnabled (e); }
    std::unique_ptr<juce::Component> content;

private:
    void layoutEditor (juce::Rectangle<int> r) override { content->setBounds (r.reduced (0, 2)); }
    std::function<void()> reloader;
};

// Seite mit Zeilen in einer oder zwei Spalten
class PropPage : public juce::Component
{
public:
    explicit PropPage (int columns = 2) : numColumns (columns) {}

    template <typename T>
    T* add (std::unique_ptr<T> row)
    {
        T* raw = row.get();
        addAndMakeVisible (*raw);
        rowsList.push_back (std::move (row));
        return raw;
    }
    // erzwingt den Beginn einer neuen Spalte
    void columnBreak () { breaks.push_back ((int) rowsList.size()); }

    void flushAll ()
    {
        for (auto& r : rowsList) r->flush();
    }
    void reloadAll ()
    {
        for (auto& r : rowsList) r->reload();
    }
    void setEditable (bool e)
    {
        for (auto& r : rowsList) r->setEditable (e);
    }
    int requiredHeight () const
    {
        int col = 0, h = 0, best = 0;
        for (int i = 0; i < (int) rowsList.size(); ++i)
        {
            if (std::find (breaks.begin(), breaks.end(), i) != breaks.end() && col + 1 < numColumns) { best = std::max (best, h); h = 0; ++col; }
            h += rowsList[(size_t) i]->preferredHeight() + 2;
        }
        return std::max (best, h) + 8;
    }
    void resized () override
    {
        const int colW = getWidth() / std::max (1, numColumns);
        int col = 0, y = 4;
        for (int i = 0; i < (int) rowsList.size(); ++i)
        {
            if (std::find (breaks.begin(), breaks.end(), i) != breaks.end() && col + 1 < numColumns) { ++col; y = 4; }
            auto& r = rowsList[(size_t) i];
            r->setBounds (col * colW + 4, y, colW - 12, r->preferredHeight());
            y += r->preferredHeight() + 2;
        }
    }

private:
    std::vector<std::unique_ptr<PropRow>> rowsList;
    std::vector<int> breaks;
    int numColumns;
};
} // namespace avc::ui
