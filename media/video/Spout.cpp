// AVC Studio – Spout senden und empfangen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Spout.h"

#if AVC_HAVE_SPOUT
 #include "SpoutDX.h"
#endif

namespace avc::media::spout
{
#if AVC_HAVE_SPOUT

bool available () { return true; }
std::string unavailableReason () { return {}; }

std::vector<std::string> senders ()
{
    spoutDX dx; // nur Namensliste (gemeinsamer Speicher), kein DirectX nötig
    return dx.GetSenderList();
}

struct Sender::Impl
{
    spoutDX dx;
    bool ready = false;
};

Sender::Sender (const std::string& name) : impl (std::make_unique<Impl>())
{
    impl->ready = impl->dx.OpenDirectX11();
    impl->dx.SetSenderName (name.c_str());
    impl->dx.SetSenderFormat (DXGI_FORMAT_R8G8B8A8_UNORM); // unsere Pixel sind RGBA
}

Sender::~Sender ()
{
    impl->dx.ReleaseSender();
    impl->dx.CloseDirectX11();
}

bool Sender::sendRgba (const std::uint8_t* data, int width, int height)
{
    return impl->ready && width > 0 && height > 0 && impl->dx.SendImage (data, (unsigned) width, (unsigned) height);
}

struct Receiver::Impl
{
    spoutDX dx;
    std::vector<std::uint8_t> buffer;
    unsigned w = 0, h = 0;
};

Receiver::Receiver (const std::string& senderName) : impl (std::make_unique<Impl>())
{
    impl->dx.OpenDirectX11();
    impl->dx.SetReceiverName (senderName.c_str());
}

Receiver::~Receiver ()
{
    impl->dx.ReleaseReceiver();
    impl->dx.CloseDirectX11();
}

bool Receiver::capture (std::vector<std::uint8_t>& rgba, int& width, int& height, bool& connected)
{
    auto& r = *impl;
    connected = r.dx.ReceiveImage (r.buffer.empty() ? nullptr : r.buffer.data(), r.w, r.h, false, false);
    if (! connected) return false;
    if (r.dx.IsUpdated())
    {
        // neuer Sender oder neue Größe: Puffer anpassen, beim nächsten Aufruf kommt das Bild
        r.w = r.dx.GetSenderWidth();
        r.h = r.dx.GetSenderHeight();
        r.buffer.assign ((size_t) r.w * r.h * 4, 0);
        return false;
    }
    if (r.buffer.empty() || ! r.dx.IsFrameNew()) return false;
    rgba = r.buffer;
    width = (int) r.w;
    height = (int) r.h;
    return true;
}

#else

bool available () { return false; }
std::string unavailableReason () { return "Spout gibt es nur unter Windows"; }
std::vector<std::string> senders () { return {}; }

struct Sender::Impl {};
Sender::Sender (const std::string&) {}
Sender::~Sender () = default;
bool Sender::sendRgba (const std::uint8_t*, int, int) { return false; }

struct Receiver::Impl {};
Receiver::Receiver (const std::string&) {}
Receiver::~Receiver () = default;
bool Receiver::capture (std::vector<std::uint8_t>&, int&, int&, bool& connected) { connected = false; return false; }

#endif
} // namespace avc::media::spout
