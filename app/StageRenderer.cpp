// SPDX-License-Identifier: AGPL-3.0-or-later
#include "StageRenderer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <thread>

#include <avc/StageMath.h>
#include "video/Ndi.h"
#include "video/Spout.h"
#include "video/Hap.h"

using namespace juce::gl;

namespace avc::media
{
namespace
{
    const char* kVertexShader = R"(
attribute vec4 position;
attribute vec2 texCoord;
varying vec2 vUv;
void main()
{
    vUv = texCoord;
    gl_Position = position;
}
)";

    // mode: -1 Kopie, 0 Normal (vormultiplizierte Ausgabe), 1 ... 7 Blend-Modes gegen den Hintergrund
    const char* kFragmentShader = R"(
varying vec2 vUv;
uniform sampler2D src;
uniform sampler2D bg;
uniform vec2 bgSize;
uniform float opacity;
uniform int mode;
uniform vec4 fx;      // brightness, contrast, saturation, gamma
uniform vec4 tint;    // rgb multiply, a = invert
uniform vec4 region;  // Ausgabe: Ausschnitt in Texturkoordinaten (u0, v0, u1, v1)
uniform vec4 blend;   // Ausgabe: weiche Kanten links, rechts, oben, unten (Anteil des Ausschnitts)
uniform float blendGamma;
uniform float maskOn;
uniform sampler2D mask;
uniform float ycocg;  // HAP Q: Textur enthaelt YCoCg (R = Co, G = Cg, B = Skalierung, A = Y)
uniform vec4 fx2;     // blur, mosaic, vignette, chroma-key an
uniform vec4 keyCol;  // Key-Farbe rgb, Toleranz
uniform vec4 fx3;     // Weichheit, Bildbreite, Bildhoehe, -
vec4 fetch (vec2 uv)
{
    vec4 s = texture2D (src, uv);
    if (ycocg > 0.5)
    {
        float scale = s.b * (255.0 / 8.0) + 1.0;
        float co = (s.r - 0.50196078431) / scale;
        float cg = (s.g - 0.50196078431) / scale;
        s = vec4 (s.a + co - cg, s.a + cg, s.a - co - cg, 1.0);
    }
    return s;
}
float edgeRamp (float t)
{
    t = clamp (t, 0.0, 1.0);
    float f = t < 0.5 ? 0.5 * pow (2.0 * t, 2.0) : 1.0 - 0.5 * pow (2.0 * (1.0 - t), 2.0);
    return pow (f, 1.0 / max (0.1, blendGamma));
}
void main()
{
    vec4 s = texture2D (src, vUv);
    if (mode == -2)
    {
        // Ausgabe auf den Projektor: weiche Kanten und Maske (Mathematik wie avc::edgeBlend)
        vec2 p = (vUv - region.xy) / max (region.zw - region.xy, vec2 (1e-6));
        float f = 1.0;
        if (blend.x > 0.0) f *= edgeRamp (p.x / blend.x);
        if (blend.y > 0.0) f *= edgeRamp ((1.0 - p.x) / blend.y);
        if (blend.z > 0.0) f *= edgeRamp ((1.0 - p.y) / blend.z);
        if (blend.w > 0.0) f *= edgeRamp (p.y / blend.w);
        vec3 c = s.rgb * f;
        if (maskOn > 0.5)
        {
            vec4 m = texture2D (mask, vec2 (p.x, 1.0 - p.y));
            c *= dot (m.rgb, vec3 (0.2126, 0.7152, 0.0722)) * m.a;
        }
        gl_FragColor = vec4 (c, 1.0);
        return;
    }
    if (mode < 0) { gl_FragColor = vec4 (s.rgb, 1.0); return; }
    vec2 uv = vUv;
    if (fx2.y > 0.0)
    {
        // Mosaik: Kantenlaenge der Bloecke wächst mit der Staerke
        vec2 cells = max (fx3.yz / (1.0 + fx2.y * 79.0), vec2 (2.0));
        uv = (floor (uv * cells) + 0.5) / cells;
    }
    if (fx2.x > 0.0)
    {
        // Weichzeichner: 24 Proben auf einer Spirale (Goldener Winkel)
        vec4 sum = vec4 (0.0);
        for (int i = 0; i < 24; ++i)
        {
            float fi = float (i) + 0.5;
            float r = sqrt (fi / 24.0) * fx2.x * 0.2;
            float ang = fi * 2.39996323;
            sum += fetch (uv + vec2 (cos (ang) * r * fx3.z / fx3.y, sin (ang) * r));
        }
        s = sum / 24.0;
    }
    else
        s = fetch (uv);
    if (fx2.w > 0.5)
    {
        // Chroma-Key: Abstand in der Farbigkeit (ohne Helligkeit), damit Schatten im Key bleiben
        vec3 k = keyCol.rgb;
        vec2 c1 = vec2 (dot (s.rgb, vec3 (-0.1687, -0.3313, 0.5)), dot (s.rgb, vec3 (0.5, -0.4187, -0.0813)));
        vec2 c2 = vec2 (dot (k, vec3 (-0.1687, -0.3313, 0.5)), dot (k, vec3 (0.5, -0.4187, -0.0813)));
        float d = distance (c1, c2) * 1.8;
        s.a *= smoothstep (keyCol.a, keyCol.a + max (fx3.x, 0.001), d);
        s.rgb *= s.a > 0.0 ? 1.0 : 0.0;
    }
    vec3 col = s.rgb;
    if (tint.a > 0.5) col = vec3 (1.0) - col;
    col = (col - 0.5) * fx.y + 0.5 + fx.x;
    float luma = dot (col, vec3 (0.2126, 0.7152, 0.0722));
    col = mix (vec3 (luma), col, fx.z);
    col = pow (clamp (col, 0.0, 1.0), vec3 (1.0 / fx.w));
    s.rgb = col * tint.rgb;
    if (fx2.z > 0.0)
        s.rgb *= 1.0 - fx2.z * smoothstep (0.35, 0.95, length (vUv - vec2 (0.5)) * 1.4142);
    float a = s.a * opacity;
    if (mode == 0) { gl_FragColor = vec4 (s.rgb * a, a); return; }
    vec3 b = texture2D (bg, gl_FragCoord.xy / bgSize).rgb;
    vec3 c = s.rgb;
    vec3 f;
    if (mode == 1)      f = min (b + c, vec3 (1.0));
    else if (mode == 2) f = b * c;
    else if (mode == 3) f = vec3 (1.0) - (vec3 (1.0) - b) * (vec3 (1.0) - c);
    else if (mode == 4) f = mix (2.0 * b * c, vec3 (1.0) - 2.0 * (vec3 (1.0) - b) * (vec3 (1.0) - c), step (0.5, b));
    else if (mode == 5) f = min (b, c);
    else if (mode == 6) f = max (b, c);
    else if (mode == 7) f = abs (b - c);
    else if (mode == 8) f = min (b / max (vec3 (1.0) - c, vec3 (0.001)), vec3 (1.0));
    else if (mode == 9) f = vec3 (1.0) - min ((vec3 (1.0) - b) / max (c, vec3 (0.001)), vec3 (1.0));
    else if (mode == 10) f = (vec3 (1.0) - 2.0 * c) * b * b + 2.0 * c * b;
    else if (mode == 11) f = mix (2.0 * b * c, vec3 (1.0) - 2.0 * (vec3 (1.0) - b) * (vec3 (1.0) - c), step (0.5, c));
    else                f = b + c - 2.0 * b * c;
    gl_FragColor = vec4 (mix (b, f, a), 1.0);
}
)";

    int blendIndex (avc::BlendMode m)
    {
        switch (m)
        {
            case avc::BlendMode::Normal: return 0;
            case avc::BlendMode::Add: return 1;
            case avc::BlendMode::Multiply: return 2;
            case avc::BlendMode::Screen: return 3;
            case avc::BlendMode::Overlay: return 4;
            case avc::BlendMode::Darken: return 5;
            case avc::BlendMode::Lighten: return 6;
            case avc::BlendMode::Difference: return 7;
            case avc::BlendMode::ColorDodge: return 8;
            case avc::BlendMode::ColorBurn: return 9;
            case avc::BlendMode::SoftLight: return 10;
            case avc::BlendMode::HardLight: return 11;
            case avc::BlendMode::Exclusion: return 12;
        }
        return 0;
    }

    struct Vertex
    {
        float x, y, z, w;
        float u, v;
    };

    // Vier Ecken (oben links, oben rechts, unten rechts, unten links) einer Ebene in Clip-Koordinaten.
    // Stage-Koordinaten: Ursprung in der Mitte, y nach oben, Pixel.
    bool layerQuad (const avc::Geometry& g, bool custom, int mw, int mh, int stageW, int stageH, Vertex out[4])
    {
        if (mw <= 0 || mh <= 0 || stageW <= 0 || stageH <= 0)
            return false;
        double sx = 1.0, sy = 1.0;
        double cl = 0, cr = 0, ct = 0, cb = 0;
        const avc::FillMode mode = custom ? avc::FillMode::Custom : g.fill;
        switch (mode)
        {
            case avc::FillMode::Fit: sx = sy = std::min ((double) stageW / mw, (double) stageH / mh); break;
            case avc::FillMode::Fill: sx = sy = std::max ((double) stageW / mw, (double) stageH / mh); break;
            case avc::FillMode::Stretch: sx = (double) stageW / mw; sy = (double) stageH / mh; break;
            case avc::FillMode::Custom:
                sx = g.scaleX;
                sy = g.lockAspect ? g.scaleX : g.scaleY;
                cl = std::clamp (g.cropLeft, 0.0, (double) mw);
                cr = std::clamp (g.cropRight, 0.0, (double) mw - cl);
                ct = std::clamp (g.cropTop, 0.0, (double) mh);
                cb = std::clamp (g.cropBottom, 0.0, (double) mh - ct);
                break;
        }
        if (cl + cr >= mw || ct + cb >= mh)
            return false;

        const double xs[4] = { -mw / 2.0 + cl, mw / 2.0 - cr, mw / 2.0 - cr, -mw / 2.0 + cl };
        const double ys[4] = { mh / 2.0 - ct, mh / 2.0 - ct, -mh / 2.0 + cb, -mh / 2.0 + cb };
        const double us[4] = { cl / mw, 1.0 - cr / mw, 1.0 - cr / mw, cl / mw };
        const double vs[4] = { ct / mh, ct / mh, 1.0 - cb / mh, 1.0 - cb / mh };

        const bool useGeo = mode == avc::FillMode::Custom;
        const double deg = juce::MathConstants<double>::pi / 180.0;
        const double ax = useGeo ? g.rotateX * deg : 0.0, ay = useGeo ? g.rotateY * deg : 0.0, az = useGeo ? g.rotateZ * deg : 0.0;
        const double pivotX = useGeo ? g.anchorX : 0.0, pivotY = useGeo ? g.anchorY : 0.0;
        const double tx = useGeo ? g.translateX : 0.0, ty = useGeo ? g.translateY : 0.0;
        const double d = 2.0 * std::max (stageW, stageH); // Kameraabstand für die Perspektive

        for (int i = 0; i < 4; ++i)
        {
            // um den Ankerpunkt skalieren und drehen
            double x = (xs[i] - pivotX) * sx, y = (ys[i] - pivotY) * sy, z = 0.0;
            double y1 = y * std::cos (ax) - z * std::sin (ax);
            double z1 = y * std::sin (ax) + z * std::cos (ax);
            double x2 = x * std::cos (ay) + z1 * std::sin (ay);
            double z2 = -x * std::sin (ay) + z1 * std::cos (ay);
            double x3 = x2 * std::cos (az) - y1 * std::sin (az);
            double y3 = x2 * std::sin (az) + y1 * std::cos (az);
            x = x3 + pivotX + tx;
            y = y3 + pivotY + ty;
            z = z2;
            const double w = std::max (0.05, (d - z) / d);
            out[i] = { (float) (x / (stageW / 2.0)), (float) (y / (stageH / 2.0)), 0.0f, (float) w,
                       (float) us[i], (float) vs[i] };
        }
        // Clip-Koordinaten (x, y, 0, w): GL teilt durch w → perspektivisch richtige Darstellung und Texturierung
        return true;
    }

    juce::Image renderTextImage (const avc::TextParams& t)
    {
        int flags = juce::Font::plain;
        if (t.bold) flags |= juce::Font::bold;
        if (t.italic) flags |= juce::Font::italic;
        const float size = (float) std::clamp (t.fontSize, 1.0, 2000.0);
        juce::Font font (juce::FontOptions().withName (juce::String::fromUTF8 (t.fontName.c_str())).withHeight (size).withStyleFlags (flags));

        juce::AttributedString as;
        juce::Justification just = juce::Justification::horizontallyCentred;
        if (t.align == avc::TextAlign::Left) just = juce::Justification::left;
        if (t.align == avc::TextAlign::Right) just = juce::Justification::right;
        as.setJustification (just);
        as.setLineSpacing ((float) std::max (0.0, (t.lineSpacing - 1.0) * size));
        as.append (juce::String::fromUTF8 (t.text.c_str()), font, juce::Colour (t.color.r, t.color.g, t.color.b, t.color.a));

        juce::TextLayout layout;
        layout.createLayout (as, 16000.0f);
        const int pad = (int) std::ceil (size * 0.1f);
        const int w = std::clamp ((int) std::ceil (layout.getWidth()) + 2 * pad, 1, 16000);
        const int h = std::clamp ((int) std::ceil (layout.getHeight()) + 2 * pad, 1, 16000);
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Graphics g (img);
            if (t.background.a > 0)
                g.fillAll (juce::Colour (t.background.r, t.background.g, t.background.b, t.background.a));
            layout.draw (g, juce::Rectangle<float> ((float) pad, (float) pad, (float) (w - 2 * pad), (float) (h - 2 * pad)));
        }
        return img;
    }

    // Testbild: Raster alle 100 px, Mittelkreuz, Kreis, Ränder und Name der Stage
    juce::Image makeTestPattern (int w, int h, const juce::String& name)
    {
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        juce::Graphics g (img);
        g.fillAll (juce::Colour (0xff101010));
        g.setColour (juce::Colour (0xff3a3a3a));
        for (int x = 0; x <= w; x += 100) g.drawVerticalLine (x, 0.0f, (float) h);
        for (int y = 0; y <= h; y += 100) g.drawHorizontalLine (y, 0.0f, (float) w);
        g.setColour (juce::Colour (0xffff8a1f));
        g.drawRect (0, 0, w, h, 4);
        g.drawLine ((float) w / 2, 0.0f, (float) w / 2, (float) h, 2.0f);
        g.drawLine (0.0f, (float) h / 2, (float) w, (float) h / 2, 2.0f);
        const float rad = 0.45f * (float) std::min (w, h);
        g.drawEllipse ((float) w / 2 - rad, (float) h / 2 - rad, 2 * rad, 2 * rad, 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions ((float) std::max (18, h / 20)));
        g.drawText (name + "  " + juce::String (w) + juce::String::fromUTF8 (" × ") + juce::String (h), 0, h / 2 + 20, w, h / 10,
                    juce::Justification::centredTop);
        return img;
    }

    // juce::Image (vormultipliziertes ARGB) → RGBA ohne Vormultiplikation
    std::vector<std::uint8_t> imageToRgba (const juce::Image& img)
    {
        std::vector<std::uint8_t> out ((size_t) img.getWidth() * (size_t) img.getHeight() * 4);
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        size_t k = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                const juce::Colour c = bd.getPixelColour (x, y); // liefert nicht vormultiplizierte Farbe
                out[k++] = c.getRed();
                out[k++] = c.getGreen();
                out[k++] = c.getBlue();
                out[k++] = c.getAlpha();
            }
        return out;
    }
} // namespace

// ------------------------------------------------------------------ GPU-Zustand

struct StageView::Gpu
{
    struct Tex
    {
        GLuint id = 0;
        int w = 0, h = 0;
        int compressed = 0;  // hap::Texture der hochgeladenen Daten (0 = RGBA)
        std::uint64_t version = 0;
        bool used = false;
    };

    std::unique_ptr<juce::OpenGLShaderProgram> shader;
    std::unique_ptr<juce::OpenGLShaderProgram::Attribute> aPos, aUv;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> uSrc, uBg, uBgSize, uOpacity, uMode, uFx, uTint;
    std::unique_ptr<juce::OpenGLShaderProgram::Uniform> uRegion, uBlend, uBlendGamma, uMaskOn, uMask, uYcocg, uFx2, uKeyCol, uFx3;
    Tex maskTex, patternTex;
    GLuint vbo = 0;
    juce::OpenGLFrameBuffer fb[2];
    int fbW = 0, fbH = 0;
    int current = 0;
    std::map<avc::InstanceId, Tex> textures;

    void upload (Tex& t, int w, int h, const std::uint8_t* rgba)
    {
        if (t.id == 0)
            glGenTextures (1, &t.id);
        glBindTexture (GL_TEXTURE_2D, t.id);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        if (t.w != w || t.h != h || t.compressed != 0)
        {
            glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            t.w = w;
            t.h = h;
            t.compressed = 0;
        }
        else
            glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }

    bool s3tc = false; // Grafikkarte kann DXT-Texturen (fast immer); sonst entpackt der Prozessor
    std::vector<std::uint8_t> scratch;

    // HAP: DXT-Blöcke direkt hochladen (keine Entpackung auf dem Prozessor)
    void uploadCompressed (Tex& t, int w, int h, int kind, const std::vector<std::uint8_t>& blocks)
    {
        const auto tex = (avc::media::hap::Texture) kind;
        if (! s3tc)
        {
            scratch.resize ((size_t) w * (size_t) h * 4);
            avc::media::hap::toRgba (tex, blocks.data(), w, h, scratch.data());
            upload (t, w, h, scratch.data());
            t.compressed = 0; // schon in RGB umgerechnet
            return;
        }
        constexpr GLenum dxt1 = 0x83F0, dxt5 = 0x83F3; // GL_COMPRESSED_RGB_S3TC_DXT1_EXT, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
        const GLenum fmt = tex == avc::media::hap::Texture::Dxt1 ? dxt1 : dxt5;
        if (t.id == 0)
            glGenTextures (1, &t.id);
        glBindTexture (GL_TEXTURE_2D, t.id);
        if (t.w != w || t.h != h || t.compressed != kind)
        {
            glCompressedTexImage2D (GL_TEXTURE_2D, 0, fmt, w, h, 0, (GLsizei) blocks.size(), blocks.data());
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            t.w = w;
            t.h = h;
            t.compressed = kind;
        }
        else
            glCompressedTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, fmt, (GLsizei) blocks.size(), blocks.data());
    }

    void draw (const Vertex v[4])
    {
        glBindBuffer (GL_ARRAY_BUFFER, vbo);
        glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (sizeof (Vertex) * 4), v, GL_STREAM_DRAW);
        glVertexAttribPointer ((GLuint) aPos->attributeID, 4, GL_FLOAT, GL_FALSE, sizeof (Vertex), nullptr);
        glEnableVertexAttribArray ((GLuint) aPos->attributeID);
        glVertexAttribPointer ((GLuint) aUv->attributeID, 2, GL_FLOAT, GL_FALSE, sizeof (Vertex), (const void*) (4 * sizeof (float)));
        glEnableVertexAttribArray ((GLuint) aUv->attributeID);
        glDrawArrays (GL_TRIANGLE_FAN, 0, 4);
        glDisableVertexAttribArray ((GLuint) aPos->attributeID);
        glDisableVertexAttribArray ((GLuint) aUv->attributeID);
    }

    // Bildschirmfüllendes Rechteck mit FBO-Texturkoordinaten (Ursprung unten links)
    static void fullQuad (Vertex v[4], float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1)
    {
        v[0] = { -1, 1, 0, 1, u0, v1 };
        v[1] = { 1, 1, 0, 1, u1, v1 };
        v[2] = { 1, -1, 0, 1, u1, v0 };
        v[3] = { -1, -1, 0, 1, u0, v0 };
    }

    void release ()
    {
        for (auto& [id, t] : textures)
            if (t.id != 0) glDeleteTextures (1, &t.id);
        textures.clear();
        if (maskTex.id != 0) glDeleteTextures (1, &maskTex.id);
        if (patternTex.id != 0) glDeleteTextures (1, &patternTex.id);
        maskTex = {};
        patternTex = {};
        if (vbo != 0) glDeleteBuffers (1, &vbo);
        vbo = 0;
        fb[0].release();
        fb[1].release();
        fbW = fbH = 0;
        aPos.reset(); aUv.reset(); uSrc.reset(); uBg.reset(); uBgSize.reset(); uOpacity.reset(); uMode.reset(); uFx.reset(); uTint.reset(); uFx2.reset(); uKeyCol.reset(); uFx3.reset();
        uRegion.reset(); uBlend.reset(); uBlendGamma.reset(); uMaskOn.reset(); uMask.reset();
        shader.reset();
    }
};

// ------------------------------------------------------------------ StageView

StageView::StageView (VideoEngine& e, EngineClock& c, const avc::VideoStage& stage, juce::Rectangle<int> r, bool monitor)
    : engine (e), clock (c), isMonitor (monitor)
{
    setStage (stage, r);
    setOpaque (true);
    context.setRenderer (this);
    context.setContinuousRepainting (true);
    context.setComponentPaintingEnabled (monitor);
    context.attachTo (*this);
}

StageView::~StageView()
{
    context.detach();
}

void StageView::setStage (const avc::VideoStage& stage, juce::Rectangle<int> r)
{
    const juce::ScopedLock sl (stageLock);
    stageIdent = stage.id;
    stageW = std::max (16, stage.width);
    stageH = std::max (16, stage.height);
    region = r.isEmpty() ? juce::Rectangle<int> (0, 0, stageW, stageH) : r.getIntersection ({ 0, 0, stageW, stageH });
    if (region.isEmpty()) region = { 0, 0, stageW, stageH };
    stageName = juce::String::fromUTF8 (stage.name.c_str());
}

void StageView::setOutput (const avc::StageOutput& o)
{
    juce::Image img;
    if (! o.mask.empty())
    {
        img = juce::ImageFileFormat::loadFrom (juce::File (juce::String::fromUTF8 (o.mask.c_str())));
        if (! img.isValid()) DBG ("Maske nicht lesbar: " << o.mask);
    }
    const juce::ScopedLock sl (stageLock);
    output = o;
    hasOutput = true;
    maskImage = img.isValid() ? img.convertedToFormat (juce::Image::ARGB) : juce::Image();
    ++maskVersion;
}

void StageView::paint (juce::Graphics& g)
{
    if (! isMonitor)
        return;
    // Beschriftung über der OpenGL-Ausgabe
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (stageName, getLocalBounds().reduced (6, 4), juce::Justification::topLeft);
    g.setColour (juce::Colours::grey.withAlpha (0.6f));
    g.drawRect (getLocalBounds());
}

void StageView::newOpenGLContextCreated ()
{
    gpu = std::make_unique<Gpu>();
    auto sh = std::make_unique<juce::OpenGLShaderProgram> (context);
    if (! sh->addVertexShader (juce::OpenGLHelpers::translateVertexShaderToV3 (kVertexShader))
        || ! sh->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (kFragmentShader))
        || ! sh->link())
    {
        DBG ("Stage-Shader: " << sh->getLastError());
        return;
    }
    gpu->shader = std::move (sh);
    gpu->aPos = std::make_unique<juce::OpenGLShaderProgram::Attribute> (*gpu->shader, "position");
    gpu->aUv = std::make_unique<juce::OpenGLShaderProgram::Attribute> (*gpu->shader, "texCoord");
    gpu->uSrc = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "src");
    gpu->uBg = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "bg");
    gpu->uBgSize = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "bgSize");
    gpu->uOpacity = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "opacity");
    gpu->uFx = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "fx");
    gpu->uTint = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "tint");
    gpu->uYcocg = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "ycocg");
    gpu->uFx2 = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "fx2");
    gpu->uKeyCol = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "keyCol");
    gpu->uFx3 = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "fx3");
    gpu->s3tc = juce::OpenGLHelpers::isExtensionSupported ("GL_EXT_texture_compression_s3tc")
                && juce::SystemStats::getEnvironmentVariable ("AVC_NO_S3TC", {}).isEmpty();
    if (juce::SystemStats::getEnvironmentVariable ("AVC_GL_INFO", {}).isNotEmpty())
        std::fprintf (stderr, "OpenGL: %s, DXT-Texturen: %s\n", (const char*) glGetString (GL_RENDERER), gpu->s3tc ? "ja" : "nein");
    gpu->uMode = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "mode");
    gpu->uRegion = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "region");
    gpu->uBlend = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "blend");
    gpu->uBlendGamma = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "blendGamma");
    gpu->uMaskOn = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "maskOn");
    gpu->uMask = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*gpu->shader, "mask");
    glGenBuffers (1, &gpu->vbo);
    context.setSwapInterval (1);
}

struct NdiOut
{
    std::unique_ptr<ndi::Sender> sender;     // NDI (wenn eingestellt)
    std::unique_ptr<spout::Sender> spout;    // Spout (wenn eingestellt)
    std::string ndiName, spoutName;
    std::vector<std::uint8_t> raw, frames[2]; // zwei Puffer: NDI liest den vorigen noch, während der nächste entsteht
    int which = 0;
    double nextAt = 0.0;
};

void StageView::setNdiName (const std::string& name)
{
    const juce::ScopedLock sl (stageLock);
    ndiName = name;
}

void StageView::setSpoutName (const std::string& name)
{
    const juce::ScopedLock sl (stageLock);
    spoutName = name;
}

void StageView::openGLContextClosing ()
{
    if (gpu) gpu->release();
    gpu.reset();
    ndi.reset();
}

void StageView::renderOpenGL ()
{
    const double scale = context.getRenderingScale();
    const int vw = juce::roundToInt (scale * getWidth()), vh = juce::roundToInt (scale * getHeight());
    glViewport (0, 0, vw, vh);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    if (gpu == nullptr || gpu->shader == nullptr || vw <= 0 || vh <= 0)
        return;

    std::string id;
    int W, H;
    juce::Rectangle<int> reg;
    avc::StageOutput out;
    bool projector;
    juce::Image mask;
    std::uint64_t maskVer;
    juce::String name;
    {
        const juce::ScopedLock sl (stageLock);
        id = stageIdent;
        W = stageW;
        H = stageH;
        reg = region;
        out = output;
        projector = hasOutput && ! isMonitor;
        mask = maskImage;
        maskVer = maskVersion;
        name = stageName;
    }

    auto& g = *gpu;
    if (g.fbW != W || g.fbH != H)
    {
        g.fb[0].release();
        g.fb[1].release();
        if (! g.fb[0].initialise (context, W, H) || ! g.fb[1].initialise (context, W, H))
            return;
        g.fbW = W;
        g.fbH = H;
    }

    const auto layers = engine.layersFor (id, clock.now());

    g.current = 0;
    g.fb[0].makeCurrentRenderingTarget();
    glViewport (0, 0, W, H);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT);
    g.fb[0].releaseAsRenderingTarget();

    g.shader->use();
    g.uSrc->set (0);
    g.uBg->set (1);
    g.uBgSize->set ((GLfloat) W, (GLfloat) H);

    for (auto& [tid, t] : g.textures)
        t.used = false;

    for (const auto& l : layers)
    {
        if (l.opacity <= 0.0)
            continue;
        auto& tex = g.textures[l.id];
        tex.used = true;
        int mw = 0, mh = 0;
        if (l.frame)
        {
            if (tex.version != l.frame->serial || tex.id == 0)
            {
                if (l.frame->compressed != 0) g.uploadCompressed (tex, l.frame->width, l.frame->height, l.frame->compressed, l.frame->rgba);
                else g.upload (tex, l.frame->width, l.frame->height, l.frame->rgba.data());
                tex.version = l.frame->serial;
            }
            mw = l.frame->width;
            mh = l.frame->height;
        }
        else if (l.text)
        {
            if (tex.version != l.textVersion || tex.id == 0)
            {
                const juce::Image img = renderTextImage (*l.text);
                const auto rgba = imageToRgba (img);
                g.upload (tex, img.getWidth(), img.getHeight(), rgba.data());
                tex.version = l.textVersion;
            }
            mw = tex.w;
            mh = tex.h;
        }
        else
            continue;

        Vertex quad[4];
        if (! layerQuad (l.geometry, l.text != nullptr, mw, mh, W, H, quad))
            continue;

        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, tex.id);
        const GLint filter = l.smooth ? GL_LINEAR : GL_NEAREST;
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        g.uOpacity->set ((GLfloat) l.opacity);
        {
            const auto& e = l.effects;
            g.uFx->set ((GLfloat) e.brightness, (GLfloat) e.contrast, (GLfloat) e.saturation, (GLfloat) std::max (0.2, e.gamma));
            g.uTint->set (e.tint.r / 255.0f, e.tint.g / 255.0f, e.tint.b / 255.0f, e.invert ? 1.0f : 0.0f);
            g.uFx2->set ((GLfloat) e.blur, (GLfloat) e.mosaic, (GLfloat) e.vignette, e.chromaKey ? 1.0f : 0.0f);
            g.uKeyCol->set (e.keyColor.r / 255.0f, e.keyColor.g / 255.0f, e.keyColor.b / 255.0f, (GLfloat) e.keyTolerance);
            g.uFx3->set ((GLfloat) e.keySoftness, (GLfloat) mw, (GLfloat) mh, 0.0f);
        }
        g.uYcocg->set (tex.compressed == (int) avc::media::hap::Texture::YCoCgDxt5 ? 1.0f : 0.0f);

        const int mode = blendIndex (l.blend);
        if (mode == 0)
        {
            g.fb[g.current].makeCurrentRenderingTarget();
            glViewport (0, 0, W, H);
            glEnable (GL_BLEND);
            glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            g.uMode->set (0);
            g.draw (quad);
            glDisable (GL_BLEND);
            g.fb[g.current].releaseAsRenderingTarget();
        }
        else
        {
            // Ping-Pong: Hintergrund kopieren, dann die Ebene mit dem Blend-Shader darüberlegen
            const int other = 1 - g.current;
            g.fb[other].makeCurrentRenderingTarget();
            glViewport (0, 0, W, H);
            glDisable (GL_BLEND);
            glActiveTexture (GL_TEXTURE0);
            glBindTexture (GL_TEXTURE_2D, g.fb[g.current].getTextureID());
            g.uMode->set (-1);
            Vertex full[4];
            Gpu::fullQuad (full);
            g.draw (full);
            glActiveTexture (GL_TEXTURE1);
            glBindTexture (GL_TEXTURE_2D, g.fb[g.current].getTextureID());
            glActiveTexture (GL_TEXTURE0);
            glBindTexture (GL_TEXTURE_2D, tex.id);
            g.uMode->set (mode);
            g.draw (quad);
            g.fb[other].releaseAsRenderingTarget();
            g.current = other;
        }
    }

    // nicht mehr benutzte Texturen freigeben
    for (auto it = g.textures.begin(); it != g.textures.end();)
    {
        if (! it->second.used)
        {
            if (it->second.id != 0) glDeleteTextures (1, &it->second.id);
            it = g.textures.erase (it);
        }
        else
            ++it;
    }

    // Testbild zum Ausrichten der Projektoren
    if (testPattern.load())
    {
        if (g.patternTex.id == 0 || g.patternTex.w != W || g.patternTex.h != H)
        {
            const auto rgba = imageToRgba (makeTestPattern (W, H, name));
            g.upload (g.patternTex, W, H, rgba.data());
        }
        g.fb[g.current].makeCurrentRenderingTarget();
        glViewport (0, 0, W, H);
        glDisable (GL_BLEND);
        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, g.patternTex.id);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        g.uMode->set (-1);
        Vertex pat[4];
        Gpu::fullQuad (pat, 0, 1, 1, 0); // Bildzeile 0 = oben
        g.draw (pat);
        g.fb[g.current].releaseAsRenderingTarget();
    }

    // NDI/Spout: zusammengesetztes Bild zurücklesen und senden (Zeilen von oben nach unten)
    std::string ndiWanted, spoutWanted;
    {
        const juce::ScopedLock sl (stageLock);
        ndiWanted = ndi::available() ? ndiName : std::string();
        spoutWanted = spout::available() ? spoutName : std::string();
    }
    if (! ndiWanted.empty() || ! spoutWanted.empty())
    {
        if (ndi == nullptr) ndi = std::make_unique<NdiOut>();
        auto& n = *ndi;
        if (n.ndiName != ndiWanted) { n.sender.reset(); n.ndiName = ndiWanted; if (! ndiWanted.empty()) n.sender = std::make_unique<ndi::Sender> (ndiWanted); }
        if (n.spoutName != spoutWanted) { n.spout.reset(); n.spoutName = spoutWanted; if (! spoutWanted.empty()) n.spout = std::make_unique<spout::Sender> (spoutWanted); }
        // höchstens 60 Bilder/s senden; das unsichtbare Fenster würde sonst so schnell wie möglich zeichnen
        const double t = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        if (n.nextAt > t) std::this_thread::sleep_for (std::chrono::duration<double> (n.nextAt - t));
        n.nextAt = std::max (n.nextAt + 1.0 / 60.0, t);
        n.raw.resize ((size_t) W * (size_t) H * 4);
        auto& out = n.frames[n.which];
        n.which ^= 1;
        out.resize (n.raw.size());
        g.fb[g.current].makeCurrentRenderingTarget();
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        glReadPixels (0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, n.raw.data());
        g.fb[g.current].releaseAsRenderingTarget();
        const size_t row = (size_t) W * 4;
        for (int y = 0; y < H; ++y) std::memcpy (out.data() + (size_t) y * row, n.raw.data() + (size_t) (H - 1 - y) * row, row);
        if (n.sender != nullptr) n.sender->sendRgba (out.data(), W, H, 60, 1);
        if (n.spout != nullptr) n.spout->sendRgba (out.data(), W, H);
    }
    else
        ndi.reset();

    const float u0 = (float) (reg.getX() / (double) W), v0 = (float) (1.0 - reg.getBottom() / (double) H);
    const float u1 = (float) (reg.getRight() / (double) W), v1 = (float) (1.0 - reg.getY() / (double) H);
    if (projector)
    {
        // Ausgang auf einen Projektor: Maske, weiche Kanten, Eckpunkt-Entzerrung
        const bool useMask = mask.isValid();
        if (useMask && g.maskTex.version != maskVer)
        {
            const auto rgba = imageToRgba (mask);
            g.upload (g.maskTex, mask.getWidth(), mask.getHeight(), rgba.data());
            g.maskTex.version = maskVer;
        }
        glActiveTexture (GL_TEXTURE2);
        glBindTexture (GL_TEXTURE_2D, useMask ? g.maskTex.id : 0);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        g.uMask->set (2);
        g.uMaskOn->set (useMask ? 1.0f : 0.0f);
        const double rw = std::max (1, reg.getWidth()), rh = std::max (1, reg.getHeight());
        g.uRegion->set (u0, v0, u1, v1);
        g.uBlend->set ((GLfloat) (out.blendLeft / rw), (GLfloat) (out.blendRight / rw), (GLfloat) (out.blendTop / rh), (GLfloat) (out.blendBottom / rh));
        g.uBlendGamma->set ((GLfloat) out.blendGamma);
        g.uMode->set (-2);
        glActiveTexture (GL_TEXTURE0);
        glBindTexture (GL_TEXTURE_2D, g.fb[g.current].getTextureID());
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        Vertex q[4];
        if (out.cornerPin)
        {
            // ganze Fensterfläche; Ecken frei, perspektivisch korrekt über Gewichte q
            glViewport (0, 0, vw, vh);
            const auto& c = out.corners;
            const auto w = avc::quadProjectiveWeights (c);
            const float us[4] = { u0, u1, u1, u0 }, vs[4] = { v1, v1, v0, v0 };
            for (int i = 0; i < 4; ++i)
            {
                const float x = (float) (c[(size_t) (2 * i)] * 2.0 - 1.0), y = (float) (1.0 - c[(size_t) (2 * i + 1)] * 2.0);
                // GL interpoliert Attribute/w linear: w = 1/q ergibt die projektive Abbildung
                const float wq = (float) (1.0 / w[(size_t) i]);
                q[i] = { x * wq, y * wq, 0.0f, wq, us[i], vs[i] };
            }
        }
        else
        {
            const double s = std::min (vw / rw, vh / rh);
            const int dw = juce::roundToInt (rw * s), dh = juce::roundToInt (rh * s);
            glViewport ((vw - dw) / 2, (vh - dh) / 2, dw, dh);
            Gpu::fullQuad (q, u0, v0, u1, v1);
        }
        g.draw (q);
        return;
    }

    // Stage (bzw. Ausschnitt) seitenrichtig in das Fenster einpassen
    glViewport (0, 0, vw, vh);
    const double rw = reg.getWidth(), rh = reg.getHeight();
    const double s = std::min (vw / rw, vh / rh);
    const int dw = juce::roundToInt (rw * s), dh = juce::roundToInt (rh * s);
    glViewport ((vw - dw) / 2, (vh - dh) / 2, dw, dh);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, g.fb[g.current].getTextureID());
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    g.uMode->set (-1);
    Vertex fit[4];
    Gpu::fullQuad (fit, u0, v0, u1, v1);
    g.draw (fit);
}

// ------------------------------------------------------------------ StageManager

class StageManager::OutputWindow : public juce::Component
{
public:
    OutputWindow (VideoEngine& e, EngineClock& c, const avc::VideoStage& stage, const avc::StageOutput& o, juce::Rectangle<int> screen)
        : view (e, c, stage, juce::Rectangle<int> (o.x, o.y, o.width, o.height), false)
    {
        view.setOutput (o);
        setOpaque (true);
        addAndMakeVisible (view);
        setMouseCursor (juce::MouseCursor::NoCursor);
        setBounds (screen);
        addToDesktop (0); // randlos, ohne Titelleiste
        setAlwaysOnTop (true);
    }
    void resized () override { view.setBounds (getLocalBounds()); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

private:
    StageView view;
};

// Unsichtbares Fenster, das eine Stage für den NDI-Ausgang zeichnet (ausserhalb aller Bildschirme;
// gezeichnet wird in Stage-Auflösung, die Fenstergröße spielt keine Rolle)
class StageManager::NdiWindow : public juce::Component
{
public:
    NdiWindow (VideoEngine& e, EngineClock& c, const avc::VideoStage& stage) : view (e, c, stage, {}, false)
    {
        view.setNdiName (stage.ndiName);
        view.setSpoutName (stage.spoutName);
        addAndMakeVisible (view);
        setBounds (-20000, -20000, 32, 18);
        addToDesktop (juce::ComponentPeer::windowIsTemporary); // ohne Taskleisten-Eintrag
        setVisible (true);
    }
    void resized () override { view.setBounds (getLocalBounds()); }

private:
    StageView view;
};

StageManager::StageManager (VideoEngine& e, EngineClock& c) : engine (e), clock (c) {}

StageManager::~StageManager()
{
    windows.clear();
    ndiWindows.clear();
}

namespace
{
    // Bildschirme in fester Reihenfolge: Hauptbildschirm zuerst
    std::vector<const juce::Displays::Display*> orderedDisplays ()
    {
        std::vector<const juce::Displays::Display*> out;
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        if (auto* p = displays.getPrimaryDisplay())
            out.push_back (p);
        for (auto& d : displays.displays)
            if (! d.isMain)
                out.push_back (&d);
        return out;
    }
}

juce::StringArray StageManager::displayNames ()
{
    juce::StringArray names;
    int i = 0;
    for (auto* d : orderedDisplays())
    {
        const auto r = d->logicalBounds;
        names.add ((i == 0 ? juce::String::fromUTF8 ("Hauptbildschirm") : juce::String::fromUTF8 ("Bildschirm ") + juce::String (i + 1))
                   + " (" + juce::String (juce::roundToInt (r.getWidth() * d->scale)) + juce::String::fromUTF8 ("×")
                   + juce::String (juce::roundToInt (r.getHeight() * d->scale)) + ")");
        ++i;
    }
    return names;
}

namespace
{
    juce::String displaySignatureNow ()
    {
        juce::String sig;
        for (auto* d : orderedDisplays())
            sig << d->logicalBounds.toString() << '@' << d->scale << ';';
        return sig;
    }
}

bool StageManager::checkDisplays ()
{
    const auto now = displaySignatureNow();
    if (now == displaySignature) return false;
    const bool first = displaySignature.isEmpty();
    displaySignature = now;
    if (first || ! outputsVisible) return false; // ohne sichtbare Ausgabe gibt es nichts neu zu setzen
    rebuild();
    return true;
}

void StageManager::configure (const std::vector<avc::VideoStage>& s)
{
    stages = s;
    avc::VideoStage audition; // ohne Ausgänge: nur der Vorschau-Monitor kann sie zeigen
    audition.id = avc::kAuditionStageId;
    audition.name = "Vorhören";
    audition.outputs.clear();
    stages.push_back (audition);
    engine.setStages (stages);
    displaySignature = displaySignatureNow();
    rebuild();
}

void StageManager::setOutputsVisible (bool visible)
{
    if (outputsVisible == visible) return;
    outputsVisible = visible;
    rebuild();
}

void StageManager::rebuild ()
{
    windows.clear();
    // NDI- und Spout-Ausgänge laufen unabhängig von „Video-Ausgabe zeigen“
    ndiWindows.clear();
    for (auto& st : stages)
        if ((! st.ndiName.empty() && ndi::available()) || (! st.spoutName.empty() && spout::available()))
            ndiWindows.push_back (std::make_unique<NdiWindow> (engine, clock, st));
    if (! outputsVisible)
        return;
    const auto displays = orderedDisplays();
    for (auto& st : stages)
        for (auto& o : st.outputs)
        {
            if (o.displayIndex < 0 || o.displayIndex >= (int) displays.size())
                continue;
            const auto screen = (o.fullscreen ? displays[(size_t) o.displayIndex]->logicalBounds
                                              : displays[(size_t) o.displayIndex]->userBounds.withSizeKeepingCentre (960.0f, 540.0f)).toNearestInt();
            windows.push_back (std::make_unique<OutputWindow> (engine, clock, st, o, screen));
            windows.back()->setVisible (true);
        }
}

juce::Component* StageManager::createMonitor (const std::string& stageId)
{
    for (auto& st : stages)
        if (st.id == stageId)
            return new StageView (engine, clock, st, {}, true);
    return nullptr;
}
} // namespace avc::media
