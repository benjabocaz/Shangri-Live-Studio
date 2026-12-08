#include "PluginEditor.h"

#if HAS_CUSTOM_ASSETS
 #include "BinaryData.h"
#endif

namespace
{
    juce::Image fitImageToMax (const juce::Image& img, int maxW, int maxH)
    {
        if (! img.isValid()) return img;
        const int w = img.getWidth();
        const int h = img.getHeight();
        if (w <= maxW && h <= maxH) return img;

        const float scale = std::min (static_cast<float> (maxW) / static_cast<float> (w),
                                      static_cast<float> (maxH) / static_cast<float> (h));
        const int nw = std::max (1, static_cast<int> (std::round (w * scale)));
        const int nh = std::max (1, static_cast<int> (std::round (h * scale)));
        return img.rescaled (nw, nh, juce::Graphics::highResamplingQuality);
    }

    void removeGreenScreen (juce::Image& img, bool trimBottomBand = false)
    {
        if (! img.isValid()) return;

        juce::Image argb = img.convertedToFormat (juce::Image::ARGB);
        const int w = argb.getWidth();
        const int h = argb.getHeight();
        const int effectiveBottom = trimBottomBand ? static_cast<int> (h * 0.84f) : h;

        juce::Image::BitmapData data (argb, juce::Image::BitmapData::readWrite);

        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                if (y >= effectiveBottom)
                {
                    data.setPixelColour (x, y, juce::Colour (0x00000000));
                    continue;
                }

                const auto px = data.getPixelColour (x, y);
                const int r = static_cast<int> (px.getRed());
                const int g = static_cast<int> (px.getGreen());
                const int b = static_cast<int> (px.getBlue());

                const int excessGreen = g - std::max (r, b);

                if (g > 85 && excessGreen > 34)
                {
                    data.setPixelColour (x, y, juce::Colour (0x00000000));
                }
                else if (g > 70 && excessGreen > 14)
                {
                    const float spill = std::clamp ((static_cast<float> (excessGreen) - 14.0f) / 22.0f, 0.0f, 1.0f);
                    const int newAlpha = static_cast<int> (std::round (px.getAlpha() * (1.0f - spill)));
                    const int clampedG = std::min (g, std::max (r, b) + 12);
                    data.setPixelColour (x, y, juce::Colour::fromRGBA (static_cast<juce::uint8> (r),
                                                                      static_cast<juce::uint8> (clampedG),
                                                                      static_cast<juce::uint8> (b),
                                                                      static_cast<juce::uint8> (std::clamp (newAlpha, 0, 255))));
                }
            }
        }

        img = argb;
    }

    void removeBlackBackground (juce::Image& img)
    {
        if (! img.isValid()) return;

        juce::Image argb = img.convertedToFormat (juce::Image::ARGB);
        const int w = argb.getWidth();
        const int h = argb.getHeight();
        juce::Image::BitmapData data (argb, juce::Image::BitmapData::readWrite);

        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const auto px = data.getPixelColour (x, y);
                const int r = static_cast<int> (px.getRed());
                const int g = static_cast<int> (px.getGreen());
                const int b = static_cast<int> (px.getBlue());
                const int maxC = std::max ({ r, g, b });

                if (maxC <= 18)
                {
                    data.setPixelColour (x, y, juce::Colour (0x00000000));
                }
                else
                {
                    const float norm  = std::clamp ((static_cast<float> (maxC) - 18.0f) / 237.0f, 0.0f, 1.0f);
                    const float alpha = std::pow (norm, 0.72f);
                    const float boost = std::min (1.0f / std::max (alpha, 0.05f), 2.1f);

                    const auto nr = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (r * boost)), 0, 255));
                    const auto ng = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (g * boost)), 0, 255));
                    const auto nb = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (b * boost)), 0, 255));
                    const auto na = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (alpha * 255.0f)), 0, 255));

                    data.setPixelColour (x, y, juce::Colour::fromRGBA (nr, ng, nb, na));
                }
            }
        }

        img = argb;
    }

    struct VenueGeometry
    {
        float yTopRatio  = 0.69f;
        float yBotRatio  = 0.96f;
        float backHalfW  = 0.25f;
        float frontHalfW = 0.41f;
        float minScale   = 0.68f;
        float maxScale   = 1.16f;
    };

    VenueGeometry getVenueGeometry (int roomIdx) noexcept
    {
        if (roomIdx == 1) // Concert Hall (escala reducida para calzar con los balcones)
            return { 0.71f, 0.92f, 0.23f, 0.40f, 0.52f, 0.92f };

        if (roomIdx == 2) // Stadium (cancha abierta desde valla 60% hasta 96%)
            return { 0.60f, 0.96f, 0.32f, 0.41f, 0.48f, 1.18f };

        // Venue (Club rock, pista de madera completa)
        return { 0.69f, 0.96f, 0.25f, 0.41f, 0.68f, 1.16f };
    }
}

//==============================================================================
// SharedLiveAssets (1 copia en RAM para todas las instancias abiertas:
// assets, perillas titanio 2x, caratulas VU 2x, chasis 2x y salas 2x)
//==============================================================================
SharedLiveAssets::SharedLiveAssets()
{
#if HAS_CUSTOM_ASSETS
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        juce::String resName (BinaryData::namedResourceList[i]);
        int dataSize = 0;
        if (const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], dataSize))
        {
            auto img = juce::ImageFileFormat::loadFrom (data, static_cast<size_t> (dataSize));
            if (! img.isValid()) continue;

            if (resName.containsIgnoreCase ("neon_shangrilive"))
            {
                auto n = fitImageToMax (img, 900, 200);
                removeBlackBackground (n);
                neonTitleImg = n;
            }
            else if (resName.containsIgnoreCase ("room_stadium"))
                stadiumImg = fitImageToMax (img, 1400, 700);
            else if (resName.containsIgnoreCase ("room_concert"))
                concertImg = fitImageToMax (img, 1400, 700);
            else if (resName.containsIgnoreCase ("room_venue"))
                venueImg = fitImageToMax (img, 1400, 700);
            else if (resName.containsIgnoreCase ("chassis_metal"))
                chassisImage = fitImageToMax (img, 1600, 1000);
            else if (resName.containsIgnoreCase ("chassis") && ! chassisImage.isValid())
                chassisImage = fitImageToMax (img, 1600, 1000);
            else if (resName.containsIgnoreCase ("src_vocals"))
            {
                auto s = fitImageToMax (img, 520, 520); removeGreenScreen (s, false); sourceImgs[0] = s;
            }
            else if (resName.containsIgnoreCase ("src_drums"))
            {
                auto s = fitImageToMax (img, 520, 520); removeGreenScreen (s, false); sourceImgs[1] = s;
            }
            else if (resName.containsIgnoreCase ("src_ensemble"))
            {
                auto s = fitImageToMax (img, 520, 520); removeGreenScreen (s, false); sourceImgs[2] = s;
            }
            else if (resName.containsIgnoreCase ("src_monitors"))
            {
                auto s = fitImageToMax (img, 520, 520); removeGreenScreen (s, false); sourceImgs[3] = s;
            }
            else if (resName.containsIgnoreCase ("src_guitar_mono"))
            {
                auto s = fitImageToMax (img, 480, 480); removeGreenScreen (s, false); sourceImgs[4] = s;
            }
            else if (resName.containsIgnoreCase ("src_guitar_stereo"))
            {
                auto s = fitImageToMax (img, 480, 480); removeGreenScreen (s, true); sourceImgs[5] = s;
            }
            else if (resName.containsIgnoreCase ("src_bass"))
            {
                auto s = fitImageToMax (img, 480, 480); removeGreenScreen (s, false); sourceImgs[6] = s;
            }
            else if (resName.containsIgnoreCase ("mic_stage_close"))
            {
                auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[0] = m;
            }
            else if (resName.containsIgnoreCase ("mic_foh_pair"))
            {
                auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[1] = m;
            }
            else if (resName.containsIgnoreCase ("mic_shotgun_l"))
            {
                auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[2] = m;
            }
            else if (resName.containsIgnoreCase ("mic_shotgun_r"))
            {
                auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[3] = m;
            }
        }
    }
#endif
}

const juce::Image& SharedLiveAssets::getOrCreateKnobCapCache (int diameterPx)
{
    const int d = std::clamp (diameterPx, 16, 160);
    auto it = knobCapCache.find (d);
    if (it != knobCapCache.end())
        return it->second;

    constexpr int scale = 2;
    const int pad = 6 * scale;
    const int imgSize = d * scale + pad * 2;
    juce::Image img (juce::Image::ARGB, imgSize, imgSize, true);

    const float cx = static_cast<float> (imgSize) * 0.5f;
    const float cy = static_cast<float> (imgSize) * 0.5f;
    const float R  = static_cast<float> (d * scale) * 0.5f;
    const float capR = R * 0.70f;

    {
        juce::Graphics g (img);
        for (int s = 3; s >= 1; --s)
        {
            const float spread = static_cast<float> (s) * 2.2f;
            const float alpha  = 0.19f * static_cast<float> (4 - s);
            g.setColour (juce::Colours::black.withAlpha (alpha));
            g.fillEllipse (cx - R + 1.2f, cy - R + 3.4f * scale + spread * 0.35f,
                           R * 2.0f + spread * 0.25f, R * 2.0f + spread * 0.25f);
        }

        // Falda exterior en aluminio anodizado oscuro de touring
        juce::ColourGradient skirt (juce::Colour (0xff3c4450), cx - R * 0.55f, cy - R * 0.55f,
                                    juce::Colour (0xff0e1117), cx + R * 0.65f, cy + R * 0.65f, true);
        g.setGradientFill (skirt);
        g.fillEllipse (cx - R, cy - R, R * 2.0f, R * 2.0f);

        g.setColour (juce::Colour (0xff6e7c8f).withAlpha (0.66f));
        g.drawEllipse (cx - R + 1.0f, cy - R + 1.0f, R * 2.0f - 2.0f, R * 2.0f - 2.0f, 1.5f);
    }

    // Tapa central de titanio torneado con reflejo anisotropico conico real + micro-surcos
    {
        juce::Image::BitmapData bm (img, juce::Image::BitmapData::readWrite);
        const int x0 = std::max (0, static_cast<int> (std::floor (cx - capR - 2.0f)));
        const int x1 = std::min (imgSize - 1, static_cast<int> (std::ceil  (cx + capR + 2.0f)));
        const int y0 = std::max (0, static_cast<int> (std::floor (cy - capR - 2.0f)));
        const int y1 = std::min (imgSize - 1, static_cast<int> (std::ceil  (cy + capR + 2.0f)));

        for (int py = y0; py <= y1; ++py)
        {
            const float dy = static_cast<float> (py) - cy;
            for (int px = x0; px <= x1; ++px)
            {
                const float dx = static_cast<float> (px) - cx;
                const float dist = std::hypot (dx, dy);
                if (dist > capR + 1.0f) continue;

                const float ang = std::atan2 (dy, dx);
                const float c2 = std::cos (2.0f * (ang + 0.68f));
                const float c1 = std::cos (ang + 2.35f);
                const float rNorm = std::clamp (dist / capR, 0.0f, 1.0f);
                const float rings = 0.030f * std::sin (dist * 1.48f);

                float lum = 0.50f + 0.26f * c2 + 0.10f * c1 + rings;
                if (rNorm > 0.88f)
                    lum += (rNorm - 0.88f) * 1.25f * (0.4f + 0.6f * std::max (0.0f, c1));

                lum = std::clamp (lum, 0.16f, 0.92f);

                const auto rCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * 176.0f)), 0, 255));
                const auto gCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * 198.0f)), 0, 255));
                const auto bCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * 224.0f)), 0, 255));

                if (dist <= capR - 0.6f)
                {
                    bm.setPixelColour (px, py, juce::Colour::fromRGBA (rCol, gCol, bCol, 255));
                }
                else
                {
                    const float edgeAlpha = std::clamp (capR + 0.6f - dist, 0.0f, 1.0f);
                    const auto existing = bm.getPixelColour (px, py);
                    bm.setPixelColour (px, py, existing.interpolatedWith (juce::Colour::fromRGBA (rCol, gCol, bCol, 255), edgeAlpha));
                }
            }
        }
    }

    {
        juce::Graphics g (img);
        g.setColour (juce::Colour (0xffb8c7d9).withAlpha (0.72f));
        g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.5f);
    }

    auto res = knobCapCache.emplace (d, std::move (img));
    return res.first->second;
}

const juce::Image& SharedLiveAssets::getOrCreateVuFaceplate (int width, int height, bool showGR)
{
    const int w = std::max (16, width);
    const int h = std::max (16, height);

    juce::Image& target = showGR ? vuFaceGr : vuFaceOut;
    int& cachedW = showGR ? vuGrW : vuOutW;
    int& cachedH = showGR ? vuGrH : vuOutH;

    if (target.isValid() && cachedW == w && cachedH == h)
        return target;

    constexpr int retinaScale = 2;
    target = juce::Image (juce::Image::RGB, w * retinaScale, h * retinaScale, true);
    juce::Graphics g (target);
    g.addTransform (juce::AffineTransform::scale (static_cast<float> (retinaScale)));

    g.fillAll (juce::Colour (0xff0e1217));

    auto r = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (w), static_cast<float> (h)).reduced (1.0f);
    g.setColour (juce::Colour (0xff0e1217));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (juce::Colour (0xff58687d));
    g.drawRoundedRectangle (r, 5.0f, 1.5f);

    auto glass = r.reduced (3.5f);
    juce::ColourGradient lamp (juce::Colour (0xffd8ecff), glass.getCentreX(), glass.getBottom(),
                               juce::Colour (0xff7da0c4), glass.getCentreX(), glass.getY(), true);
    g.setGradientFill (lamp);
    g.fillRoundedRectangle (glass, 3.0f);

    const float pivotX = glass.getCentreX();
    const float pivotY = glass.getBottom() + 14.0f;
    const float rad = glass.getHeight() + 5.0f;

    juce::Path scaleArc;
    scaleArc.addCentredArc (pivotX, pivotY, rad * 0.86f, rad * 0.86f, 0.0f, -0.75f, 0.75f, true);
    g.setColour (juce::Colour (0xff141d26));
    g.strokePath (scaleArc, juce::PathStrokeType (1.4f));

    juce::Path redArc;
    redArc.addCentredArc (pivotX, pivotY, rad * 0.86f, rad * 0.86f, 0.0f, 0.35f, 0.75f, true);
    g.setColour (juce::Colour (0xffc92a2a));
    g.strokePath (redArc, juce::PathStrokeType (2.4f));

    g.setColour (juce::Colour (0xff141d26));
    g.setFont (juce::Font (juce::FontOptions (9.2f).withStyle ("Bold")));
    g.drawText (showGR ? "GR  dB" : "VU  OUT", glass.reduced (6.0f, 2.0f), juce::Justification::bottomLeft);
    g.drawText ("-20    -10    -5    0   +3", glass.reduced (8.0f, 3.0f), juce::Justification::centredTop);

    cachedW = w;
    cachedH = h;
    return target;
}

const juce::Image& SharedLiveAssets::getOrCreateEditorBg (int width, int height, bool stageExpanded)
{
    const int w = std::max (1, width);
    const int h = std::max (1, height);

    juce::Image& target = stageExpanded ? bgExpanded : bgNormal;
    int& cachedW = stageExpanded ? bgExpW : bgNormW;
    int& cachedH = stageExpanded ? bgExpH : bgNormH;

    if (target.isValid() && cachedW == w && cachedH == h)
        return target;

    constexpr int retinaScale = 2;
    target = juce::Image (juce::Image::RGB, w * retinaScale, h * retinaScale, true);
    juce::Graphics g (target);
    g.addTransform (juce::AffineTransform::scale (static_cast<float> (retinaScale)));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);

    juce::Rectangle<int> bounds (0, 0, w, h);

    if (chassisImage.isValid())
    {
        g.drawImage (chassisImage, bounds.toFloat(), juce::RectanglePlacement::fillDestination);
        g.setColour (juce::Colour (0xff0c1016).withAlpha (0.24f));
        g.fillRect (bounds);
        bounds.removeFromLeft (18);
        bounds.removeFromRight (18);
    }
    else
    {
        juce::ColourGradient bg (juce::Colour (0xff232a34), 0.0f, 0.0f,
                                 juce::Colour (0xff10141a), 0.0f, static_cast<float> (h), false);
        g.setGradientFill (bg);
        g.fillRect (bounds);

        auto drawSteelRail = [&] (juce::Rectangle<int> r)
        {
            juce::ColourGradient steel (juce::Colour (0xff2b333e), static_cast<float> (r.getX()), 0.0f,
                                        juce::Colour (0xff11151b), static_cast<float> (r.getRight()), 0.0f, false);
            g.setGradientFill (steel);
            g.fillRect (r);
            g.setColour (juce::Colour (0xff5c6c80).withAlpha (0.35f));
            g.drawVerticalLine (r.getX() + 1, 0.0f, static_cast<float> (h));
            g.drawVerticalLine (r.getRight() - 2, 0.0f, static_cast<float> (h));
        };
        drawSteelRail (bounds.removeFromLeft (18));
        drawSteelRail (bounds.removeFromRight (18));
    }

    auto header = bounds.removeFromTop (68);
    g.setColour (juce::Colour (0xff0d1117).withAlpha (0.90f));
    g.fillRect (header);
    g.setColour (juce::Colour (0xff5cb8ed).withAlpha (0.55f));
    g.drawHorizontalLine (header.getBottom() - 1, static_cast<float> (header.getX()), static_cast<float> (header.getRight()));

    if (neonTitleImg.isValid())
    {
        const juce::Rectangle<float> neonRect (static_cast<float> (header.getX()) + 12.0f,
                                               static_cast<float> (header.getY()) + 4.0f,
                                               348.0f, 42.0f);
        g.drawImage (neonTitleImg, neonRect,
                     juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);

        g.setColour (juce::Colour (0xff64c2f5));
        g.setFont (juce::Font (juce::FontOptions (9.0f).withStyle ("Bold")));
        g.drawText ("FOH LIVE VENUES  |  3D 4-MIC STAGE  |  PARALLEL CONCERT FX",
                    juce::Rectangle<int> (header.getX() + 14, header.getY() + 49, 358, 14),
                    juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (juce::Colour (0xfff0f6fc));
        g.setFont (juce::Font (juce::FontOptions (21.0f).withStyle ("Bold")));
        g.drawText ("SHANGRI-LIVE STUDIO", header.reduced (14, 8).removeFromTop (26), juce::Justification::centredLeft);

        g.setColour (juce::Colour (0xff64c2f5));
        g.setFont (juce::Font (juce::FontOptions (9.6f).withStyle ("Bold")));
        g.drawText ("FOH LIVE VENUES  |  3D 4-MIC STAGE  |  PARALLEL CONCERT FX",
                    header.reduced (14, 0).withTrimmedTop (38), juce::Justification::centredLeft);
    }

    auto presetBar = bounds.removeFromTop (32);
    g.setColour (juce::Colour (0xff12171f).withAlpha (0.90f));
    g.fillRect (presetBar);
    g.setColour (juce::Colour (0xff3a4657).withAlpha (0.75f));
    g.drawHorizontalLine (presetBar.getBottom() - 1, static_cast<float> (presetBar.getX()), static_cast<float> (presetBar.getRight()));

    auto drawPanel = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (juce::Colour (0xff131820).withAlpha (0.80f));
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (juce::Colour (0xff4e5e73).withAlpha (0.85f));
        g.drawRoundedRectangle (r.toFloat(), 6.0f, 1.15f);

        g.setColour (juce::Colour (0xff7e8fa3));
        g.fillEllipse (static_cast<float> (r.getX() + 6), static_cast<float> (r.getY() + 6), 5.5f, 5.5f);
        g.fillEllipse (static_cast<float> (r.getRight() - 12), static_cast<float> (r.getY() + 6), 5.5f, 5.5f);

        g.setColour (juce::Colour (0xff7fd4ff));
        g.setFont (juce::Font (juce::FontOptions (10.2f).withStyle ("Bold")));
        g.drawText (title, r.reduced (18, 5).removeFromTop (16), juce::Justification::centredLeft);
    };

    if (stageExpanded)
    {
        drawPanel ({ 24, 108, 1212, 668 }, "LIVE VENUE 3D STAGE  (EXPANDED VIEW)");
    }
    else
    {
        drawPanel ({ 24,   108, 256, 450 }, "LIVE CONCERT FX & VENUE");
        drawPanel ({ 292,  108, 656, 450 }, "LIVE VENUE 3D STAGE");
        drawPanel ({ 960,  108, 276, 450 }, "ECHO CHAMBERS & IR");
        drawPanel ({ 24,   568, 576, 208 }, "FOH CONSOLE EQ");
        drawPanel ({ 612,  568, 476, 208 }, "OUTBOARD & PARALLEL COMP");
        drawPanel ({ 1100, 568, 136, 208 }, "MASTER");

        g.setColour (juce::Colour (0xff465466).withAlpha (0.55f));
        g.drawHorizontalLine (286, 36.0f, 268.0f);
        g.drawHorizontalLine (394, 36.0f, 268.0f);
        g.drawVerticalLine (916, 598.0f, 766.0f);
    }

    cachedW = w;
    cachedH = h;
    return target;
}

const juce::Image& SharedLiveAssets::getOrCreateStageRoomBg (int roomIdx, int width, int height)
{
    const int r = std::clamp (roomIdx, 0, 2);
    const int w = std::max (1, width);
    const int h = std::max (1, height);
    const size_t sizeSlot = (w > 900) ? 1u : 0u;
    const size_t idx = static_cast<size_t> (r) * 2u + sizeSlot;

    if (stageRoomCache[idx].isValid() && stageRoomW[idx] == w && stageRoomH[idx] == h)
        return stageRoomCache[idx];

    juce::Image activeRoom;
    if (r == 2)      activeRoom = stadiumImg.isValid() ? stadiumImg : venueImg;
    else if (r == 1) activeRoom = concertImg.isValid() ? concertImg : venueImg;
    else             activeRoom = venueImg.isValid()   ? venueImg   : concertImg;

    if (activeRoom.isValid())
    {
        constexpr int retinaScale = 2;
        stageRoomCache[idx] = juce::Image (juce::Image::RGB, w * retinaScale, h * retinaScale, false);
        juce::Graphics bgG (stageRoomCache[idx]);
        bgG.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        bgG.drawImage (activeRoom,
                       juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (w * retinaScale), static_cast<float> (h * retinaScale)),
                       juce::RectanglePlacement::fillDestination);
    }
    else
    {
        stageRoomCache[idx] = {};
    }

    stageRoomW[idx] = w;
    stageRoomH[idx] = h;
    return stageRoomCache[idx];
}

//==============================================================================
// TouringMetalLookAndFeel (Perillas compartidas en RAM via SharedLiveAssets)
//==============================================================================
TouringMetalLookAndFeel::TouringMetalLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff12161c));
    setColour (juce::ComboBox::textColourId, juce::Colour (0xffe8eef5));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff4c596b));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff151920));
    setColour (juce::PopupMenu::textColourId, juce::Colour (0xffe8eef5));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff4ea8de));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xff0c1015));
    setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe2eaf2));
    setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b1016));
}

void TouringMetalLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                                float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                                juce::Slider&)
{
    auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                          static_cast<float> (width), static_cast<float> (height)).reduced (7.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float cx = bounds.getCentreX();
    const float cy = bounds.getCentreY();
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    constexpr int numTicks = 11;
    const float tickR = radius + 4.2f;
    for (int i = 0; i < numTicks; ++i)
    {
        const float frac = static_cast<float> (i) / static_cast<float> (numTicks - 1);
        const float a = rotaryStartAngle + frac * (rotaryEndAngle - rotaryStartAngle);
        const float tx = cx + std::sin (a) * tickR;
        const float ty = cy - std::cos (a) * tickR;
        const bool lit = frac <= sliderPos + 0.01f;
        const float dotR = (i == 0 || i == 5 || i == 10) ? 1.55f : 1.15f;
        g.setColour (lit ? juce::Colour (0xff64c2f5) : juce::Colour (0xff3c4552));
        g.fillEllipse (tx - dotR, ty - dotR, dotR * 2.0f, dotR * 2.0f);
    }

    const int diamInt = std::max (16, static_cast<int> (std::round (radius * 2.0f)));
    const auto& capImg = assets->getOrCreateKnobCapCache (diamInt);
    const float drawSize = static_cast<float> (diamInt) + 12.0f;
    g.drawImage (capImg,
                 juce::Rectangle<float> (cx - drawSize * 0.5f, cy - drawSize * 0.5f, drawSize, drawSize),
                 juce::RectanglePlacement::stretchToFit);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -radius * 0.86f, 3.0f, radius * 0.48f, 1.3f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
    g.setColour (juce::Colour (0xff0e131a));
    g.fillPath (pointer);

    juce::Path tip;
    tip.addRoundedRectangle (-0.75f, -radius * 0.82f, 1.5f, radius * 0.28f, 0.7f);
    tip.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
    g.setColour (juce::Colour (0xfff2f8ff));
    g.fillPath (tip);
}

void TouringMetalLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                            int, int, int, int, juce::ComboBox&)
{
    auto area = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height)).reduced (0.5f);
    g.setColour (juce::Colour (0xff12161c));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (juce::Colour (0xff4e5d70));
    g.drawRoundedRectangle (area, 4.0f, 1.0f);

    juce::Path arrow;
    const float ax = static_cast<float> (width) - 13.0f;
    const float ay = static_cast<float> (height) * 0.5f - 2.0f;
    arrow.addTriangle (ax, ay, ax + 7.0f, ay, ax + 3.5f, ay + 4.5f);
    g.setColour (juce::Colour (0xff64c2f5));
    g.fillPath (arrow);
}

void TouringMetalLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                    const juce::Colour&, bool isHighlighted, bool isDown)
{
    auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool toggled = button.getToggleState();
    g.setColour (isDown || toggled ? juce::Colour (0xff4ea8de)
                                   : (isHighlighted ? juce::Colour (0xff2b3440) : juce::Colour (0xff1a2028)));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (juce::Colour (0xff6b8099));
    g.drawRoundedRectangle (area, 4.0f, 1.1f);
}

void TouringMetalLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                                bool isHighlighted, bool)
{
    auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool isOn = button.getToggleState();

    g.setColour (isOn ? juce::Colour (0xff1b2c3b) : (isHighlighted ? juce::Colour (0xff222831) : juce::Colour (0xff14181e)));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (isOn ? juce::Colour (0xff5cb8ed) : juce::Colour (0xff3f4a59));
    g.drawRoundedRectangle (area, 4.0f, isOn ? 1.4f : 1.0f);

    const float ledR = 3.8f;
    const float ledX = area.getX() + 9.0f;
    const float ledY = area.getCentreY();

    if (isOn)
    {
        g.setColour (juce::Colour (0xff56ccf2).withAlpha (0.38f));
        g.fillEllipse (ledX - ledR * 1.8f, ledY - ledR * 1.8f, ledR * 3.6f, ledR * 3.6f);
        g.setColour (juce::Colour (0xff80dfff));
    }
    else
    {
        g.setColour (juce::Colour (0xff313945));
    }
    g.fillEllipse (ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f);

    g.setColour (isOn ? juce::Colour (0xfff0f7ff) : juce::Colour (0xff8b98a8));
    g.setFont (juce::Font (juce::FontOptions (9.1f).withStyle ("Bold")));
    g.drawText (button.getButtonText(), area.withTrimmedLeft (16.0f).reduced (2.0f, 0.0f), juce::Justification::centredLeft);
}

//==============================================================================
// AnalogVuMeter (Caratula FOH 2x cacheada + pausa automatica si esta oculto)
//==============================================================================
AnalogVuMeter::AnalogVuMeter (ShangriLiveStudioProcessor& proc) : processor (proc)
{
    setOpaque (true);
    startTimerHz (24);
}

void AnalogVuMeter::timerCallback()
{
    if (! isShowing())
        return;

    float target = 0.0f;
    if (showGR)
        target = 1.0f - (std::clamp (processor.getCompGrDb(), 0.0f, 20.0f) / 20.0f);
    else
        target = juce::jmap (std::clamp (processor.getOutputVuDb(), -36.0f, 3.0f), -36.0f, 3.0f, 0.0f, 1.0f);

    const float next = smoothedNeedle * 0.70f + target * 0.30f;
    smoothedNeedle = (std::abs (next - target) < 0.0005f) ? target : next;

    if (std::abs (smoothedNeedle - lastPaintedNeedle) > 0.0014f)
    {
        lastPaintedNeedle = smoothedNeedle;
        repaint (getLocalBounds().reduced (4));
    }
}

void AnalogVuMeter::paint (juce::Graphics& g)
{
    const auto& face = assets->getOrCreateVuFaceplate (getWidth(), getHeight(), showGR);
    g.drawImage (face, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    auto glass = getLocalBounds().toFloat().reduced (4.5f);
    const float pivotX = glass.getCentreX();
    const float pivotY = glass.getBottom() + 14.0f;
    const float rad = glass.getHeight() + 5.0f;
    const float needleAngle = juce::jmap (smoothedNeedle, 0.0f, 1.0f, -0.75f, 0.75f);

    g.saveState();
    g.reduceClipRegion (glass.toNearestInt());
    g.setColour (juce::Colour (0xff10161c));
    g.drawLine (pivotX, pivotY,
                pivotX + std::sin (needleAngle) * (rad * 0.92f),
                pivotY - std::cos (needleAngle) * (rad * 0.92f),
                1.8f);
    g.restoreState();
}

//==============================================================================
// Live4MicStagePad (Opaco + Punteros cacheados + 15 Hz + pausa isShowing())
//==============================================================================
Live4MicStagePad::Live4MicStagePad (ShangriLiveStudioProcessor& proc)
    : processor (proc), apvts (proc.apvts)
{
    setOpaque (true);

    pRoomOn      = apvts.getRawParameterValue ("roomOn");
    pPhaseAlign  = apvts.getRawParameterValue ("phaseAlign");
    pMainStereo  = apvts.getRawParameterValue ("mainStereo");
    pMode        = apvts.getRawParameterValue ("mode");
    pRoom        = apvts.getRawParameterValue ("room");
    pWalls       = apvts.getRawParameterValue ("walls");
    pSource      = apvts.getRawParameterValue ("source");
    pMonitorType = apvts.getRawParameterValue ("monitorType");
    pPairSpread  = apvts.getRawParameterValue ("pairSpread");

    for (size_t i = 0; i < 4; ++i)
    {
        const juce::String pfx = "mic" + juce::String (static_cast<int> (i) + 1);
        pMicX[i]    = apvts.getRawParameterValue (pfx + "X");
        pMicY[i]    = apvts.getRawParameterValue (pfx + "Y");
        pMicGain[i] = apvts.getRawParameterValue (pfx + "Gain");
    }

    startTimerHz (15);
}

Live4MicStagePad::~Live4MicStagePad()
{
    endDragGesture();
}

void Live4MicStagePad::beginDragGesture (int standIdx)
{
    endDragGesture();

    dragGestureStand  = std::clamp (standIdx, 0, 3);
    dragGestureLinked = linkShotguns && (dragGestureStand == 2 || dragGestureStand == 3);
    dragGestureActive = true;

    const juce::String pfx = "mic" + juce::String (dragGestureStand + 1);
    if (auto* pX = apvts.getParameter (pfx + "X")) pX->beginChangeGesture();
    if (auto* pY = apvts.getParameter (pfx + "Y")) pY->beginChangeGesture();

    if (dragGestureLinked)
    {
        const int partner = (dragGestureStand == 2) ? 3 : 2;
        const juce::String partnerPfx = "mic" + juce::String (partner + 1);
        if (auto* ppX = apvts.getParameter (partnerPfx + "X")) ppX->beginChangeGesture();
        if (auto* ppY = apvts.getParameter (partnerPfx + "Y")) ppY->beginChangeGesture();
    }
}

void Live4MicStagePad::endDragGesture()
{
    if (! dragGestureActive) return;

    const juce::String pfx = "mic" + juce::String (dragGestureStand + 1);
    if (auto* pX = apvts.getParameter (pfx + "X")) pX->endChangeGesture();
    if (auto* pY = apvts.getParameter (pfx + "Y")) pY->endChangeGesture();

    if (dragGestureLinked)
    {
        const int partner = (dragGestureStand == 2) ? 3 : 2;
        const juce::String partnerPfx = "mic" + juce::String (partner + 1);
        if (auto* ppX = apvts.getParameter (partnerPfx + "X")) ppX->endChangeGesture();
        if (auto* ppY = apvts.getParameter (partnerPfx + "Y")) ppY->endChangeGesture();
    }

    dragGestureActive = false;
    dragGestureStand  = -1;
    dragGestureLinked = false;
}

Live4MicStagePad::VisualSnapshot Live4MicStagePad::captureSnapshot() const
{
    VisualSnapshot s;
    s.roomOn     = loadP (pRoomOn) >= 0.5f;
    s.phaseSafe  = loadP (pPhaseAlign) >= 0.5f;
    s.mainStereo = loadP (pMainStereo) >= 0.5f;
    s.modeIdx    = static_cast<int> (loadP (pMode));
    s.roomIdx    = static_cast<int> (loadP (pRoom));
    s.wallsLive  = static_cast<int> (loadP (pWalls));
    s.sourceIdx  = static_cast<int> (loadP (pSource));
    s.monitorIdx = static_cast<int> (loadP (pMonitorType));
    s.soloMask   = processor.getSoloMask();
    s.pairSpread = loadP (pPairSpread);

    for (size_t i = 0; i < 4; ++i)
    {
        s.x[i] = loadP (pMicX[i]);
        s.y[i] = loadP (pMicY[i]);
        s.g[i] = loadP (pMicGain[i]);
    }
    return s;
}

void Live4MicStagePad::timerCallback()
{
    if (! isShowing())
        return;

    const auto cur = captureSnapshot();
    if (cur.modeIdx == 0 && selectedStand == 0)
        setSelectedStand (1);

    if (! snapshotInitialized || cur.differsFrom (lastSnapshot))
    {
        lastSnapshot = cur;
        snapshotInitialized = true;
        repaint();
    }
}

void Live4MicStagePad::setSelectedStand (int idx)
{
    const int modeIdx = static_cast<int> (loadP (pMode));
    int clamped = std::clamp (idx, 0, 3);
    if (modeIdx == 0 && clamped == 0)
        clamped = 1;

    if (selectedStand != clamped)
    {
        selectedStand = clamped;
        if (onSelectedStandChanged) onSelectedStandChanged (selectedStand);
        repaint();
    }
}

void Live4MicStagePad::centerStand (int idx)
{
    const juce::String pfx = "mic" + juce::String (std::clamp (idx, 0, 3) + 1);
    if (auto* pX = apvts.getParameter (pfx + "X"))
    {
        pX->beginChangeGesture();
        pX->setValueNotifyingHost (0.5f);
        pX->endChangeGesture();
    }
}

juce::Point<float> Live4MicStagePad::getStandBasePos (int idx, juce::Rectangle<float> area) const
{
    const auto i = static_cast<size_t> (std::clamp (idx, 0, 3));
    const float mx = loadP (pMicX[i]);
    const float my = loadP (pMicY[i]);
    const int roomIdx = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const auto geom = getVenueGeometry (roomIdx);

    const float yTop  = area.getY() + area.getHeight() * geom.yTopRatio;
    const float yBot  = area.getY() + area.getHeight() * geom.yBotRatio;
    const float sy    = juce::jmap (my, 0.0f, 1.0f, yTop, yBot);
    const float halfW = juce::jmap (my, 0.0f, 1.0f, area.getWidth() * geom.backHalfW, area.getWidth() * geom.frontHalfW);
    const float sx    = area.getCentreX() + mx * halfW;
    return { sx, sy };
}

float Live4MicStagePad::getStandScale (int idx) const
{
    const float my = loadP (pMicY[static_cast<size_t> (std::clamp (idx, 0, 3))]);
    const int roomIdx = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const auto geom = getVenueGeometry (roomIdx);
    return juce::jmap (my, 0.0f, 1.0f, geom.minScale, geom.maxScale);
}

float Live4MicStagePad::getStandVisualHeight (int idx, float scale) const
{
    static constexpr std::array<float, 4> baseHeights { 120.0f, 138.0f, 148.0f, 148.0f };
    const float baseH = baseHeights[static_cast<size_t> (std::clamp (idx, 0, 3))];
    const float padFactor = std::clamp (static_cast<float> (getHeight()) / 360.0f, 0.88f, 1.48f);
    return baseH * scale * padFactor;
}

juce::Rectangle<float> Live4MicStagePad::getStandTagRect (int idx, juce::Rectangle<float> area) const
{
    const auto base = getStandBasePos (idx, area);
    const float sc  = getStandScale (idx);
    const float vh  = getStandVisualHeight (idx, sc);
    const float tagW = (idx == 0) ? 130.0f : 108.0f;
    const float tagX = std::clamp (base.x - tagW * 0.5f, area.getX() + 4.0f, area.getRight() - tagW - 4.0f);
    const float tagY = std::max (area.getY() + 26.0f, base.y - vh - 12.0f);
    return { tagX, tagY, tagW, 15.0f };
}

int Live4MicStagePad::findTargetStand (juce::Point<float> pt, juce::Rectangle<float> area, float& outMinDist, bool preferSelected) const
{
    const int modeIdx = static_cast<int> (loadP (pMode));
    std::uint8_t effectiveMask = processor.getSoloMask();
    if (modeIdx == 0) effectiveMask &= static_cast<std::uint8_t> (~0x01u);
    const bool anySolo = (effectiveMask != 0);

    auto isStandVisible = [&] (int i)
    {
        if (modeIdx == 0 && i == 0) return false;
        if (anySolo && (((effectiveMask >> i) & 0x01u) == 0)) return false;
        return loadP (pMicGain[static_cast<size_t> (i)]) > 0.005f;
    };

    for (int i = 3; i >= 0; --i)
    {
        if (! isStandVisible (i)) continue;
        if (getStandTagRect (i, area).expanded (3.0f).contains (pt))
        {
            outMinDist = 0.0f;
            return i;
        }
    }

    auto distToStand = [&] (int i)
    {
        const auto base = getStandBasePos (i, area);
        const float sc  = getStandScale (i);
        const float vh  = getStandVisualHeight (i, sc);
        const juce::Point<float> topPt (base.x, base.y - vh * 0.82f);
        const juce::Point<float> midPt (base.x, base.y - vh * 0.42f);
        return std::min ({ pt.getDistanceFrom (base), pt.getDistanceFrom (topPt), pt.getDistanceFrom (midPt) });
    };

    if (preferSelected && isStandVisible (selectedStand))
    {
        const float selDist = distToStand (selectedStand);
        if (selDist < 36.0f)
        {
            outMinDist = selDist;
            return selectedStand;
        }
    }

    outMinDist = 1e9f;
    int best = (modeIdx == 0 && selectedStand == 0) ? 1 : selectedStand;
    for (int i = 0; i < 4; ++i)
    {
        if (! isStandVisible (i)) continue;
        const float d = distToStand (i);
        if (d < outMinDist)
        {
            outMinDist = d;
            best = i;
        }
    }
    return best;
}

void Live4MicStagePad::drawAmpFallback (juce::Graphics& g, float cx, float floorY, int sourceIdx, float scale, float alpha) const
{
    auto drawCabinet = [&] (float x, float y, float w, float h, juce::Colour tolex, juce::Colour grille, int speakers)
    {
        g.setColour (tolex.withAlpha (alpha));
        g.fillRoundedRectangle (x - w * 0.5f, y - h, w, h, 3.0f * scale);
        g.setColour (juce::Colour (0xff7da6c9).withAlpha (0.85f * alpha));
        g.drawRoundedRectangle (x - w * 0.5f, y - h, w, h, 3.0f * scale, 1.2f);
        g.setColour (grille.withAlpha (0.92f * alpha));
        g.fillRect (x - w * 0.43f, y - h * 0.88f, w * 0.86f, h * 0.78f);

        g.setColour (juce::Colour (0xff101318).withAlpha (0.55f * alpha));
        if (speakers == 1)
        {
            const float r = std::min (w, h) * 0.28f;
            g.fillEllipse (x - r, y - h * 0.48f - r, r * 2.0f, r * 2.0f);
        }
        else
        {
            const float r = std::min (w * 0.22f, h * 0.22f);
            g.fillEllipse (x - w * 0.22f - r, y - h * 0.48f - r, r * 2.0f, r * 2.0f);
            g.fillEllipse (x + w * 0.22f - r, y - h * 0.48f - r, r * 2.0f, r * 2.0f);
        }
    };

    if (sourceIdx == 4)
        drawCabinet (cx, floorY, 64.0f * scale, 54.0f * scale, juce::Colour (0xff1d2128), juce::Colour (0xff5d6978), 1);
    else if (sourceIdx == 5)
    {
        drawCabinet (cx - 42.0f * scale, floorY, 58.0f * scale, 48.0f * scale, juce::Colour (0xff1d2128), juce::Colour (0xff5d6978), 1);
        drawCabinet (cx + 42.0f * scale, floorY, 58.0f * scale, 48.0f * scale, juce::Colour (0xff1d2128), juce::Colour (0xff5d6978), 1);
    }
    else
    {
        drawCabinet (cx, floorY, 72.0f * scale, 66.0f * scale, juce::Colour (0xff171a20), juce::Colour (0xff363d47), 2);
    }
}

void Live4MicStagePad::drawTipsOverlay (juce::Graphics& g, juce::Rectangle<float> area, int sourceIdx) const
{
    const float w = std::min (275.0f, area.getWidth() * 0.46f);
    const float h = 138.0f;
    juce::Rectangle<float> card (area.getRight() - w - 10.0f, area.getY() + 30.0f, w, h);

    g.setColour (juce::Colour (0xff10141b).withAlpha (0.94f));
    g.fillRoundedRectangle (card, 6.0f);
    g.setColour (juce::Colour (0xff5cb8ed));
    g.drawRoundedRectangle (card, 6.0f, 1.3f);

    static const std::array<juce::String, 7> titles {
        "LIVE TIPS: VOCALS (FOH)",
        "LIVE TIPS: DRUMS (ARENA)",
        "LIVE TIPS: ENSEMBLE / BAND",
        "LIVE TIPS: PA / MONITORS",
        "LIVE TIPS: GUITAR MONO",
        "LIVE TIPS: GUITAR STEREO",
        "LIVE TIPS: BASS RIG"
    };

    static const std::array<juce::String, 7> bodies {
        "1. Rock Slap: Enable LIVE CONCERT FX (Slap + Throw, 85-105ms).\n"
        "2. FOH Depth: 1:STAGE CLOSE + 2:FOH PAIR + DE-MUD ON for clean lyrics.\n"
        "3. Stadium Chorus: Raise 3:SHOTGUN L + 4:SHOTGUN R linked.",

        "1. Live Punch: 1:STAGE CLOSE Stereo + 2:FOH PAIR + API 550A EQ.\n"
        "2. Arena Smash: Enable PAR CRUSH routed to Stage Mics.\n"
        "3. Stadium Tail: Push SHOTGUN L/R back with AIR / TAIL open.",

        "1. Live Broadcast: 1:STAGE CLOSE + 2:FOH PAIR centered in Concert Hall.\n"
        "2. Wide Balcony: Add linked SHOTGUN L/R at the sides.\n"
        "3. Glue: Try Routing 'Stage / FX -> Comp-EQ' with Mastering Tube.",

        "1. PA Throw: Select JBL PA Wedge + Venue or Stadium.\n"
        "2. Controlled Bounce: Keep FOH PAIR low and DE-MUD enabled.\n"
        "3. Wide Crowd: Blend SHOTGUN L/R for realistic arena dispersion.",

        "1. Stage Bite: 1:STAGE CLOSE near cab + Neve Drive at 30%.\n"
        "2. Club Air: Add 2:FOH PAIR in Venue for live room sustain.\n"
        "3. Solo Throw: Enable LIVE CONCERT FX (Arena Throw) on lead parts.",

        "1. Stereo Rig: Enable CLOSE STEREO + open FOH PAIR WIDE.\n"
        "2. Arena Wall: Add linked SHOTGUN L/R in Concert or Stadium.\n"
        "3. Lush Tail: Subtle Chamber 8 + Slap + Throw.",

        "1. Tight Sub: 1:STAGE CLOSE centered + Comp SC FILTER ON.\n"
        "2. Live Weight: Subtle FOH PAIR with EQ HPF at 40-50Hz.\n"
        "3. Clean Low-End: Keep PHASE SAFE locked on all stands."
    };

    const size_t idx = static_cast<size_t> (std::clamp (sourceIdx, 0, 6));
    auto inner = card.reduced (9.0f, 7.0f);

    g.setColour (juce::Colour (0xff7fd4ff));
    g.setFont (juce::Font (juce::FontOptions (9.4f).withStyle ("Bold")));
    g.drawText (titles[idx], inner.removeFromTop (15.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xffdce6f2));
    g.setFont (juce::Font (juce::FontOptions (8.7f)));
    g.drawFittedText (bodies[idx], inner.toNearestInt(), juce::Justification::topLeft, 9);
}

void Live4MicStagePad::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12161e));

    auto area = getLocalBounds().toFloat().reduced (2.0f);
    const bool roomIsOn   = loadP (pRoomOn) >= 0.5f;
    const int modeIdx     = static_cast<int> (loadP (pMode));
    const int roomIdx     = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const int wallsLive   = static_cast<int> (loadP (pWalls));
    const int sourceIdx   = static_cast<int> (loadP (pSource));
    const int monitorIdx  = static_cast<int> (loadP (pMonitorType));
    const bool phaseOk    = loadP (pPhaseAlign) >= 0.5f;
    const bool mainStereo = loadP (pMainStereo) >= 0.5f;
    const float pairW     = loadP (pPairSpread);

    juce::Path clip;
    clip.addRoundedRectangle (area, 6.0f);
    g.saveState();
    g.reduceClipRegion (clip);

    const int targetW = std::max (1, static_cast<int> (std::round (area.getWidth())));
    const int targetH = std::max (1, static_cast<int> (std::round (area.getHeight())));
    const auto& roomBgImg = assets->getOrCreateStageRoomBg (roomIdx, targetW, targetH);

    if (roomBgImg.isValid())
    {
        g.drawImage (roomBgImg, area, juce::RectanglePlacement::stretchToFit);
        const float dimAlpha = ! roomIsOn ? 0.72f : (wallsLive ? 0.10f : 0.30f);
        g.setColour (juce::Colour (0xff0b0e14).withAlpha (dimAlpha));
        g.fillRect (area);
    }
    else
    {
        juce::ColourGradient bg (juce::Colour (0xff232a36), area.getTopLeft(), juce::Colour (0xff0f131a), area.getBottomRight(), false);
        g.setGradientFill (bg);
        g.fillRect (area);
    }

    const float stageAlpha = roomIsOn ? 1.0f : 0.35f;
    const float srcFloorX = area.getCentreX();
    const bool isCabinetSource = (sourceIdx >= 4);
    const bool isConcert = (roomIdx == 1);
    const bool isStadium = (roomIdx == 2);

    float floorRatio = 0.625f;
    if (isStadium)      floorRatio = isCabinetSource ? 0.554f : 0.558f;
    else if (isConcert) floorRatio = isCabinetSource ? 0.646f : 0.652f;
    else                floorRatio = isCabinetSource ? 0.622f : 0.626f;

    const float srcFloorY = area.getY() + area.getHeight() * floorRatio;
    float roomScale = isStadium ? 0.36f : (isConcert ? 0.60f : 0.68f);
    if (isConcert && sourceIdx == 1)
        roomScale *= 0.88f;

    const size_t sIdx = static_cast<size_t> (std::clamp (sourceIdx, 0, 6));
    const auto& srcImg = assets->sourceImgs[sIdx];
    if (srcImg.isValid())
    {
        static constexpr std::array<float, 7> srcHeightRatios { 0.33f, 0.36f, 0.37f, 0.31f, 0.19f, 0.24f, 0.30f };
        static constexpr std::array<float, 7> srcBottomMargin { 0.04f, 0.05f, 0.10f, 0.05f, 0.15f, 0.27f, 0.06f };

        const float drawH  = area.getHeight() * srcHeightRatios[sIdx] * roomScale;
        const float aspect = static_cast<float> (srcImg.getWidth()) / std::max (1.0f, static_cast<float> (srcImg.getHeight()));
        const float drawW  = drawH * aspect;
        const float yNudge = drawH * srcBottomMargin[sIdx];

        const float shadowW = std::clamp (drawW * 0.62f, 26.0f, 108.0f);
        const float shadowH = std::clamp (shadowW * 0.10f, 4.0f, 9.0f);
        g.setColour (juce::Colours::black.withAlpha (0.30f * stageAlpha));
        g.fillEllipse (srcFloorX - shadowW * 0.5f, srcFloorY - shadowH * 0.45f, shadowW, shadowH);

        juce::Rectangle<float> srcDest (srcFloorX - drawW * 0.5f, srcFloorY - drawH + yNudge, drawW, drawH);
        g.setOpacity (stageAlpha);
        g.drawImage (srcImg, srcDest, juce::RectanglePlacement::stretchToFit);
        g.setOpacity (1.0f);
    }
    else if (sourceIdx >= 4)
    {
        g.setColour (juce::Colours::black.withAlpha (0.30f * stageAlpha));
        g.fillEllipse (srcFloorX - 42.0f * roomScale, srcFloorY - 4.0f, 84.0f * roomScale, 8.0f);
        drawAmpFallback (g, srcFloorX, srcFloorY + 4.0f, sourceIdx, roomScale, stageAlpha);
    }

    static const std::array<juce::String, 7> srcLabels {
        "SOURCE: VOCALS", "SOURCE: DRUMS", "SOURCE: ENSEMBLE", "PA / MONITORS",
        "GUITAR CAB (MONO)", "GUITAR CAB (STEREO)", "BASS AMP (LOW END)"
    };
    juce::String srcLbl = srcLabels[sIdx];
    if (sourceIdx == 3)
        srcLbl = (monitorIdx == 0 ? "PA: ALTEC MAIN" : (monitorIdx == 1 ? "PA: NS-10 NEAR" : "PA: JBL WEDGE"));

    g.setColour (juce::Colour (0xff0e1218).withAlpha (0.86f * stageAlpha));
    g.fillRoundedRectangle (srcFloorX - 72.0f, area.getY() + 28.0f, 144.0f, 15.5f, 3.5f);
    g.setColour (juce::Colour (0xffc8d8e8).withAlpha (0.90f * stageAlpha));
    g.drawRoundedRectangle (srcFloorX - 72.0f, area.getY() + 28.0f, 144.0f, 15.5f, 3.5f, 0.9f);
    g.setFont (juce::Font (juce::FontOptions (8.5f).withStyle ("Bold")));
    g.drawText (srcLbl, static_cast<int> (srcFloorX - 72), static_cast<int> (area.getY() + 28), 144, 16, juce::Justification::centred);

    if (linkShotguns && roomIsOn)
    {
        if (loadP (pMicGain[2]) > 0.005f && loadP (pMicGain[3]) > 0.005f)
        {
            const auto p3 = getStandBasePos (2, area);
            const auto p4 = getStandBasePos (3, area);
            g.setColour (juce::Colour (0xff64c2f5).withAlpha (0.55f));
            float dash[2] = { 4.0f, 4.0f };
            g.drawDashedLine (juce::Line<float> (p3, p4), dash, 2, 1.3f);
        }
    }

    std::array<int, 4> order { 0, 1, 2, 3 };
    std::sort (order.begin(), order.end(), [this] (int a, int b)
    {
        return loadP (pMicY[static_cast<size_t> (a)]) < loadP (pMicY[static_cast<size_t> (b)]);
    });

    static const std::array<juce::String, 4> baseNames { "STAGE CLOSE", "FOH PAIR", "SHOTGUN L", "SHOTGUN R" };
    static const std::array<juce::Colour, 4> cols {
        juce::Colour (0xff64c2f5),
        juce::Colour (0xfff2a65a),
        juce::Colour (0xffa8dadc),
        juce::Colour (0xffe8eef5)
    };

    std::uint8_t effectiveMask = processor.getSoloMask();
    if (modeIdx == 0) effectiveMask &= static_cast<std::uint8_t> (~0x01u);
    const bool anySolo = (effectiveMask != 0);

    for (int idx : order)
    {
        const auto uIdx  = static_cast<size_t> (idx);
        const float gain = loadP (pMicGain[uIdx]);
        const bool mutedBySolo   = anySolo && (((effectiveMask >> idx) & 0x01u) == 0);
        const bool mutedByReverb = (modeIdx == 0 && idx == 0);

        if (gain <= 0.005f || mutedBySolo || mutedByReverb)
            continue;

        const auto base   = getStandBasePos (idx, area);
        const float sc    = getStandScale (idx);
        const float vh    = getStandVisualHeight (idx, sc);

        const float mx    = loadP (pMicX[uIdx]);
        const float my    = loadP (pMicY[uIdx]);
        const float distM = AcousticEngine::computeStandDistanceMeters (roomIdx, mx, my);
        const float alpha = stageAlpha;
        const auto col    = cols[uIdx];
        const bool active = (idx == selectedStand || idx == hoveredStand) && roomIsOn;

        const float haloRx = (active ? 24.0f : 18.0f) * sc;
        const float haloRy = (active ? 8.0f  : 5.8f)  * sc;

        g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
        g.fillEllipse (base.x - 16.0f * sc, base.y - 4.0f * sc, 32.0f * sc, 9.0f * sc);

        g.setColour (col.withAlpha ((active ? 0.30f : 0.14f) * alpha));
        g.fillEllipse (base.x - haloRx, base.y - haloRy, haloRx * 2.0f, haloRy * 2.0f);
        g.setColour (col.withAlpha ((active ? 0.95f : 0.58f) * alpha));
        g.drawEllipse (base.x - haloRx, base.y - haloRy, haloRx * 2.0f, haloRy * 2.0f, active ? 1.8f : 1.1f);

        const auto& mImg = assets->micImgs[uIdx];
        float widthStretch = 1.0f;
        if (idx == 1)
            widthStretch = juce::jmap (pairW, 0.0f, 1.5f, 0.88f, 1.12f);

        if (mImg.isValid())
        {
            const float aspect = static_cast<float> (mImg.getWidth()) / std::max (1.0f, static_cast<float> (mImg.getHeight()));
            const float drawW  = vh * aspect * widthStretch;
            const float baseYOffset = (idx >= 2) ? (9.5f * sc) : (4.0f * sc);
            juce::Rectangle<float> dest (base.x - drawW * 0.5f, base.y - vh + baseYOffset, drawW, vh);

            g.setOpacity (alpha);
            g.drawImage (mImg, dest, juce::RectanglePlacement::stretchToFit);
            g.setOpacity (1.0f);
        }

        juce::String tag = juce::String (idx + 1) + ":" + baseNames[uIdx];
        if (idx == 0 && mainStereo) tag += " ST";
        tag += " " + juce::String (distM, 1) + "m";

        const auto tagRect = getStandTagRect (idx, area);
        g.setColour (juce::Colour (0xff0e1218).withAlpha (0.92f * stageAlpha));
        g.fillRoundedRectangle (tagRect, 3.0f);
        g.setColour (col.withAlpha (active ? 1.0f : 0.90f * alpha));
        g.drawRoundedRectangle (tagRect, 3.0f, active ? 1.4f : 0.85f);
        g.setFont (juce::Font (juce::FontOptions (8.3f).withStyle ("Bold")));
        g.drawText (tag, tagRect.toNearestInt(), juce::Justification::centred);
    }

    if (roomIsOn)
    {
        const int hudStand = (modeIdx == 0 && selectedStand == 0) ? 1 : selectedStand;
        const auto uHud = static_cast<size_t> (hudStand);
        const float selX = loadP (pMicX[uHud]);
        const float selY = loadP (pMicY[uHud]);
        const float selDist = AcousticEngine::computeStandDistanceMeters (roomIdx, selX, selY);

        juce::String panStr = "CENTER (0.00)";
        if (selX < -0.02f) panStr = juce::String (std::abs (selX) * 100.0f, 0) + "% L";
        else if (selX > 0.02f) panStr = juce::String (selX * 100.0f, 0) + "% R";

        juce::Rectangle<float> hud (area.getRight() - 196.0f, area.getBottom() - 42.0f, 188.0f, 35.0f);
        g.setColour (juce::Colour (0xff0e1218).withAlpha (0.88f));
        g.fillRoundedRectangle (hud, 4.0f);
        g.setColour (cols[uHud].withAlpha (0.85f));
        g.drawRoundedRectangle (hud, 4.0f, 1.0f);

        g.setFont (juce::Font (juce::FontOptions (8.5f).withStyle ("Bold")));
        g.drawText ("SELECTED: " + juce::String (hudStand + 1) + ":" + baseNames[uHud],
                    hud.reduced (7.0f, 3.0f).removeFromTop (14.0f), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xffdce6f2));
        g.drawText ("DIST: " + juce::String (selDist, 1) + "m  |  PAN: " + panStr,
                    hud.reduced (7.0f, 3.0f).removeFromBottom (14.0f), juce::Justification::centredLeft);
    }

    if (showTipsOverlay)
        drawTipsOverlay (g, area, sourceIdx);

    g.restoreState();

    g.setColour ((roomIsOn && wallsLive) ? juce::Colour (0xff5cb8ed) : juce::Colour (0xff485466));
    g.drawRoundedRectangle (area, 6.0f, (roomIsOn && wallsLive) ? 2.0f : 1.4f);

    auto topBar = area.reduced (8.0f).removeFromTop (16.0f);
    g.setColour (juce::Colour (0xff0e1218).withAlpha (0.86f));
    g.fillRoundedRectangle (topBar.expanded (4.0f, 2.0f), 3.0f);

    g.setColour (juce::Colour (0xff8fd4ff).withAlpha (roomIsOn ? 1.0f : 0.55f));
    g.setFont (juce::Font (juce::FontOptions (9.8f).withStyle ("Bold")));
    juce::String roomTitle = (roomIdx == 0 ? "VENUE (ROCK CLUB 24m)" : ((roomIdx == 1) ? "CONCERT (GRAND HALL 34m)" : "STADIUM (OPEN ARENA 65m)"));
    roomTitle += (wallsLive ? "  |  LIVE HALL" : "  |  CROWD DAMPED");
    if (modeIdx == 0) roomTitle += "  |  100% WET";
    g.drawText (roomTitle, topBar, juce::Justification::centredLeft);

    if (! roomIsOn)
    {
        g.setColour (juce::Colour (0xff94a3b8));
        g.drawText ("STAGE BYPASSED", topBar, juce::Justification::centredRight);
    }
    else
    {
        g.setColour (phaseOk ? juce::Colour (0xff7ee08c) : juce::Colour (0xfff2a65a));
        g.drawText (phaseOk ? "[OK] PHASE LOCKED" : "[!] FREE DELAY", topBar, juce::Justification::centredRight);
    }
}

void Live4MicStagePad::mouseMove (const juce::MouseEvent& e)
{
    auto area = getLocalBounds().toFloat().reduced (2.0f);
    float dist = 0.0f;
    const int nearest = findTargetStand (e.position, area, dist, true);
    const int newHover = (dist < 40.0f) ? nearest : -1;

    if (newHover != hoveredStand)
    {
        hoveredStand = newHover;
        setMouseCursor (hoveredStand >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void Live4MicStagePad::mouseExit (const juce::MouseEvent&)
{
    hoveredStand = -1;
    if (! isDragging) setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void Live4MicStagePad::mouseDown (const juce::MouseEvent& e)
{
    auto area = getLocalBounds().toFloat().reduced (2.0f);
    float dist = 0.0f;
    const int target = findTargetStand (e.position, area, dist, true);
    if (dist >= 1e8f) return;

    setSelectedStand (target);
    isDragging = true;
    beginDragGesture (selectedStand);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);

    const auto currentBase = getStandBasePos (selectedStand, area);
    if (dist < 48.0f)
        dragOffset = currentBase - e.position;
    else
    {
        dragOffset = { 0.0f, 0.0f };
        updateStandFromBasePoint (selectedStand, e.position, area);
    }
    repaint();
}

void Live4MicStagePad::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto area = getLocalBounds().toFloat().reduced (2.0f);
    float dist = 0.0f;
    const int nearest = findTargetStand (e.position, area, dist, true);
    if (dist < 48.0f)
    {
        setSelectedStand (nearest);
        centerStand (nearest);
    }
}

void Live4MicStagePad::mouseDrag (const juce::MouseEvent& e)
{
    if (! isDragging) return;
    auto area = getLocalBounds().toFloat().reduced (2.0f);
    updateStandFromBasePoint (selectedStand, e.position + dragOffset, area);
}

void Live4MicStagePad::mouseUp (const juce::MouseEvent& e)
{
    isDragging = false;
    endDragGesture();
    mouseMove (e);
}

void Live4MicStagePad::updateStandFromBasePoint (int idx, juce::Point<float> targetBase, juce::Rectangle<float> area)
{
    const int roomIdx = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const auto geom = getVenueGeometry (roomIdx);

    const float yTop = area.getY() + area.getHeight() * geom.yTopRatio;
    const float yBot = area.getY() + area.getHeight() * geom.yBotRatio;

    const float normY = juce::jlimit (0.0f, 1.0f, (targetBase.y - yTop) / std::max (1.0f, yBot - yTop));
    const float halfW = juce::jmap (normY, 0.0f, 1.0f, area.getWidth() * geom.backHalfW, area.getWidth() * geom.frontHalfW);
    float normX = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * ((targetBase.x - area.getCentreX()) / std::max (1.0f, halfW)));

    if (snapToCenter && std::abs (normX - 0.5f) < 0.032f)
        normX = 0.5f;

    const juce::String pfx = "mic" + juce::String (idx + 1);
    if (auto* pX = apvts.getParameter (pfx + "X")) pX->setValueNotifyingHost (normX);
    if (auto* pY = apvts.getParameter (pfx + "Y")) pY->setValueNotifyingHost (normY);

    if (linkShotguns && (idx == 2 || idx == 3))
    {
        const int partner = (idx == 2) ? 3 : 2;
        const juce::String partnerPfx = "mic" + juce::String (partner + 1);
        if (auto* ppX = apvts.getParameter (partnerPfx + "X")) ppX->setValueNotifyingHost (1.0f - normX);
        if (auto* ppY = apvts.getParameter (partnerPfx + "Y")) ppY->setValueNotifyingHost (normY);
    }
}

//==============================================================================
// ShangriLiveStudioEditor
//==============================================================================
ShangriLiveStudioEditor::ShangriLiveStudioEditor (ShangriLiveStudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), vuMeter (p), roomPad (p)
{
    setOpaque (true);
    setLookAndFeel (&metalLAF);
    setSize (1260, 790);

    pMode   = audioProcessor.apvts.getRawParameterValue ("mode");
    pSource = audioProcessor.apvts.getRawParameterValue ("source");

    addAndMakeVisible (vuMeter);
    addAndMakeVisible (roomPad);

    roomPad.onSelectedStandChanged = [this] (int selIdx) { updateSelectedStandButtonsUI (selIdx); };

    presetLbl.setText ("PRESETS", juce::dontSendNotification);
    presetLbl.setColour (juce::Label::textColourId, juce::Colour (0xff64c2f5));
    presetLbl.setFont (juce::Font (juce::FontOptions (9.6f).withStyle ("Bold")));
    addAndMakeVisible (presetLbl);

    presetBox.addItemList ({
        "01. Stadium Rock Vocal (Slap + Throw)",
        "02. Venue Club - Intimate Lead Vocal",
        "03. Concert Hall - Epic Arena Vocal",
        "04. Venue - Live Drum Kit Punch",
        "05. Stadium - Massive Arena Drums",
        "06. Concert Hall - Live Full Band",
        "07. Venue - Rock Guitar Cab Live",
        "08. Stadium - Wide Stereo Guitar Wall",
        "09. Venue - Live Bass Rig Weight",
        "10. JBL PA Wedge - Stage Re-Mic",
        "11. Pure Parallel Slap & Throw (No Stage)",
        "12. Concert Hall - 100% Wet Reverb Bus"
    }, 1);
    const int savedPreset = static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0));
    presetBox.setSelectedItemIndex (std::clamp (savedPreset, 0, presetBox.getNumItems() - 1), juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        audioProcessor.apvts.state.setProperty ("currentPreset", idx, nullptr);
        applyFactoryPreset (idx);
    };
    addAndMakeVisible (presetBox);

    snapCenterBtn.setToggleState (true, juce::dontSendNotification);
    snapCenterBtn.onClick = [this] { roomPad.setSnapToCenter (snapCenterBtn.getToggleState()); };
    addAndMakeVisible (snapCenterBtn);

    link34Btn.setToggleState (true, juce::dontSendNotification);
    link34Btn.onClick = [this] { roomPad.setLinkShotguns (link34Btn.getToggleState()); };
    addAndMakeVisible (link34Btn);

    centerSelBtn.onClick = [this] { roomPad.centerStand (roomPad.getSelectedStand()); };
    addAndMakeVisible (centerSelBtn);

    hqModeBtn.onClick = [this] { updateHqModeButtonText(); };
    addAndMakeVisible (hqModeBtn);

    tipsBtn.setClickingTogglesState (true);
    tipsBtn.onClick = [this] { roomPad.setShowTipsOverlay (tipsBtn.getToggleState()); };
    addAndMakeVisible (tipsBtn);

    expandStageBtn.setClickingTogglesState (true);
    expandStageBtn.onClick = [this]
    {
        stageExpanded = expandStageBtn.getToggleState();
        expandStageBtn.setButtonText (stageExpanded ? "SHOW RACKS" : "EXPAND STAGE");
        resized();
        repaint();
    };
    addAndMakeVisible (expandStageBtn);

    // Solo Multiple + Solo al unisono cuando LINK 3+4 esta activo
    auto setupSolo = [this] (juce::TextButton& b, int idx)
    {
        b.setClickingTogglesState (true);
        b.onClick = [this, idx]
        {
            std::uint8_t mask = audioProcessor.getSoloMask();
            if (link34Btn.getToggleState() && (idx == 2 || idx == 3))
            {
                const bool bothOn = ((mask & 0x0Cu) == 0x0Cu);
                if (bothOn) mask = static_cast<std::uint8_t> (mask & ~0x0Cu);
                else        mask = static_cast<std::uint8_t> (mask | 0x0Cu);
            }
            else
            {
                mask = static_cast<std::uint8_t> (mask ^ (1u << idx));
            }
            audioProcessor.setSoloMask (mask);
            updateSoloButtonsUI();
            roomPad.repaint();
        };
        addAndMakeVisible (b);
    };
    setupSolo (solo1Btn, 0);
    setupSolo (solo2Btn, 1);
    setupSolo (solo3Btn, 2);
    setupSolo (solo4Btn, 3);

    addAndMakeVisible (phaseAlignBtn);
    addAndMakeVisible (phaseInvBtn);
    addAndMakeVisible (liveFxBtn);
    addAndMakeVisible (roomDeMudBtn);
    addAndMakeVisible (mainStereoBtn);
    addAndMakeVisible (roomOnBtn);
    addAndMakeVisible (chamberOnBtn);
    addAndMakeVisible (eqOnBtn);
    addAndMakeVisible (compOnBtn);
    addAndMakeVisible (compScLinkBtn);
    addAndMakeVisible (compScFiltBtn);
    addAndMakeVisible (parCompOnBtn);

    vuModeBtn.onClick = [this]
    {
        const bool next = ! vuMeter.isShowingGainReduction();
        vuMeter.setShowGainReduction (next);
        vuModeBtn.setButtonText (next ? "VU: GR" : "VU: OUT");
    };
    addAndMakeVisible (vuModeBtn);

    loadIRBtn.onClick = [this] { openIRFileChooser(); };
    addAndMakeVisible (loadIRBtn);

    lastIrName = audioProcessor.getLoadedIRName();
    irNameLbl.setText (lastIrName, juce::dontSendNotification);
    irNameLbl.setJustificationType (juce::Justification::centredLeft);
    irNameLbl.setColour (juce::Label::textColourId, juce::Colour (0xff9eb2c7));
    irNameLbl.setFont (juce::Font (juce::FontOptions (9.5f)));
    addAndMakeVisible (irNameLbl);

    setupCombo (modeBox,       { "Reverb", "Live Stage" }, modeLbl, "MODE");
    setupCombo (chainBox,      { "EQ-Comp -> Stage / FX", "Comp-EQ -> Stage / FX", "Stage -> EQ-Comp -> FX", "Stage -> Comp-EQ -> FX", "Stage / FX -> Comp-EQ" }, chainLbl, "ROUTING");
    setupCombo (liveFxModeBox, { "Vocal Slap", "Arena Throw", "Slap + Throw" }, liveFxModeLbl, "FX MODE");
    setupCombo (liveFxToneBox, { "Tape / Warm", "PA Horn", "Bright Air" }, liveFxToneLbl, "FX TONE");
    setupCombo (sourceBox,     { "Vocals", "Drums", "Ensemble", "PA / Monitors", "Guitar Cab (Mono)", "Guitar Cab (Stereo)", "Bass Amp (Low End)" }, sourceLbl, "STAGE SOURCE");
    setupCombo (monitorBox,    { "Altec Main", "NS-10 Nearfield", "JBL PA Wedge" }, monitorLbl, "PA / MONITOR");
    setupCombo (roomBox,       { "Venue (Club)", "Concert Hall", "Stadium" }, roomLbl, "LIVE VENUE");
    setupCombo (wallsBox,      { "Crowd Damped", "Live / Empty" }, wallsLbl, "ACOUSTICS");
    setupCombo (eqTubeBox,     { "Neve Class-A", "Pultec 12AX7", "API 2520", "SSL Clean" }, eqTubeLbl, "CONSOLE PREAMP");
    setupCombo (chamberBox,    { "Chamber 1 (Bright)", "Chamber 3 (Classic)", "Chamber 5 (Deep)", "Chamber 8 (Dense)", "Custom WAV IR" }, chamberLbl, "ECHO CHAMBER");
    setupCombo (eqTypeBox,     { "Neve 1073 (British)", "Pultec EQP-1A (Tube)", "API 550A (Punch)", "SSL 4000E (Clean)" }, eqTypeLbl, "EQ MODEL");
    setupCombo (compBox,       { "1176LN (FET)", "LA-2A (Opto)", "Mastering (Tube)" }, compLbl, "COMP MODEL");
    setupCombo (parRouteBox,   { "All Bus", "Stage Mics", "Chamber" }, parRouteLbl, "PAR ROUTE");

    eqLowFreqBox.addItemList  ({ "60 Hz", "110 Hz", "220 Hz" }, 1);
    eqMidFreqBox.addItemList  ({ "350 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz" }, 1);
    eqHighFreqBox.addItemList ({ "10 kHz", "12 kHz", "16 kHz" }, 1);
    addAndMakeVisible (eqLowFreqBox);
    addAndMakeVisible (eqMidFreqBox);
    addAndMakeVisible (eqHighFreqBox);

    setupKnob (liveFxTimeSlider, liveFxTimeLbl, "SLAP (ms)");
    setupKnob (liveFxMixSlider,  liveFxMixLbl,  "FX BLEND");
    setupKnob (inGainSlider,     inGainLbl,     "INPUT");
    setupKnob (driveSlider,      driveLbl,      "DRIVE");

    setupStandKnob (mic1GainSlider, mic1SelBtn, "1: CLOSE",   0);
    setupStandKnob (mic2GainSlider, mic2SelBtn, "2: FOH",     1);
    setupStandKnob (mic3GainSlider, mic3SelBtn, "3: SHOT L",  2);
    setupStandKnob (mic4GainSlider, mic4SelBtn, "4: SHOT R",  3);
    updateSelectedStandButtonsUI (0);

    auto beginShotgunLink = [this] (int standIdx, int partnerIdx)
    {
        roomPad.setSelectedStand (standIdx);
        endLinkedShotgunGesture();
        if (link34Btn.getToggleState())
        {
            const juce::String dstId = "mic" + juce::String (partnerIdx + 1) + "Gain";
            if (auto* pDst = audioProcessor.apvts.getParameter (dstId))
            {
                pDst->beginChangeGesture();
                linkedShotgunPartnerIdx = partnerIdx;
            }
        }
    };

    mic3GainSlider.onDragStart = [beginShotgunLink] { beginShotgunLink (2, 3); };
    mic4GainSlider.onDragStart = [beginShotgunLink] { beginShotgunLink (3, 2); };
    mic3GainSlider.onDragEnd   = [this] { endLinkedShotgunGesture(); };
    mic4GainSlider.onDragEnd   = [this] { endLinkedShotgunGesture(); };

    auto syncShotgunGain = [this] (int srcStand, int dstStand, juce::Slider& srcSlider, juce::Slider& dstSlider)
    {
        if (syncingShotgunGains || isApplyingPreset || ! link34Btn.getToggleState() || ! srcSlider.isMouseButtonDown())
            return;

        syncingShotgunGains = true;
        const juce::String srcId = "mic" + juce::String (srcStand + 1) + "Gain";
        const juce::String dstId = "mic" + juce::String (dstStand + 1) + "Gain";
        if (auto* pSrc = audioProcessor.apvts.getParameter (srcId))
        {
            if (auto* pDst = audioProcessor.apvts.getParameter (dstId))
            {
                const float normVal = pSrc->getValue();
                pDst->setValueNotifyingHost (normVal);
                dstSlider.setValue (pDst->convertFrom0to1 (normVal), juce::dontSendNotification);
            }
        }
        syncingShotgunGains = false;
    };

    mic3GainSlider.onValueChange = [this, syncShotgunGain] { syncShotgunGain (2, 3, mic3GainSlider, mic4GainSlider); };
    mic4GainSlider.onValueChange = [this, syncShotgunGain] { syncShotgunGain (3, 2, mic4GainSlider, mic3GainSlider); };

    setupKnob (pairWidthSlider, pairWidthLbl, "FOH WIDE");
    setupKnob (airTailSlider,   airTailLbl,   "AIR / TAIL");
    setupKnob (chMixSlider,     chMixLbl,     "SEND");
    setupKnob (chDecaySlider,   chDecayLbl,   "DECAY");
    setupKnob (chPreSlider,     chPreLbl,     "PRE-DELAY");
    setupKnob (chWidthSlider,   chWidthLbl,   "WIDTH");

    setupKnob (eqHpfSlider,      eqHpfLbl,      "HPF");
    setupKnob (eqLowSlider,      eqLowLbl,      "LOW");
    setupKnob (eqMidSlider,      eqMidLbl,      "MID");
    setupKnob (eqHighSlider,     eqHighLbl,     "HIGH");

    setupKnob (compThreshSlider, compThreshLbl, "THRESHOLD");
    setupKnob (compMixSlider,    compMixLbl,    "MIX");
    setupKnob (parAmtSlider,     parAmtLbl,     "PAR BLEND");
    setupKnob (outGainSlider,    outGainLbl,    "OUTPUT");

    auto& v = audioProcessor.apvts;
    phaseAlignAtt = std::make_unique<ButtonAtt> (v, "phaseAlign", phaseAlignBtn);
    phaseInvAtt   = std::make_unique<ButtonAtt> (v, "phaseInvert", phaseInvBtn);
    hqModeAtt     = std::make_unique<ButtonAtt> (v, "hqMode", hqModeBtn);
    liveFxAtt     = std::make_unique<ButtonAtt> (v, "liveFxOn", liveFxBtn);
    roomDeMudAtt  = std::make_unique<ButtonAtt> (v, "roomDeMud", roomDeMudBtn);
    mainStereoAtt = std::make_unique<ButtonAtt> (v, "mainStereo", mainStereoBtn);
    roomOnAtt     = std::make_unique<ButtonAtt> (v, "roomOn", roomOnBtn);
    chamberOnAtt  = std::make_unique<ButtonAtt> (v, "chamberOn", chamberOnBtn);
    eqOnAtt       = std::make_unique<ButtonAtt> (v, "eqOn", eqOnBtn);
    compOnAtt     = std::make_unique<ButtonAtt> (v, "compOn", compOnBtn);
    compScLinkAtt = std::make_unique<ButtonAtt> (v, "compScLink", compScLinkBtn);
    compScFiltAtt = std::make_unique<ButtonAtt> (v, "compScFilter", compScFiltBtn);
    parCompOnAtt  = std::make_unique<ButtonAtt> (v, "parCompOn", parCompOnBtn);
    updateHqModeButtonText();

    modeAtt       = std::make_unique<ComboAtt> (v, "mode", modeBox);
    chainAtt      = std::make_unique<ComboAtt> (v, "chainOrder", chainBox);
    liveFxModeAtt = std::make_unique<ComboAtt> (v, "liveFxMode", liveFxModeBox);
    liveFxToneAtt = std::make_unique<ComboAtt> (v, "liveFxTone", liveFxToneBox);
    sourceAtt     = std::make_unique<ComboAtt> (v, "source", sourceBox);
    monitorAtt    = std::make_unique<ComboAtt> (v, "monitorType", monitorBox);
    roomAtt       = std::make_unique<ComboAtt> (v, "room", roomBox);
    wallsAtt      = std::make_unique<ComboAtt> (v, "walls", wallsBox);
    chamberAtt    = std::make_unique<ComboAtt> (v, "chamberType", chamberBox);
    eqTypeAtt     = std::make_unique<ComboAtt> (v, "eqType", eqTypeBox);
    eqTubeAtt     = std::make_unique<ComboAtt> (v, "eqTubeModel", eqTubeBox);
    eqLowFreqAtt  = std::make_unique<ComboAtt> (v, "eqLowFreq", eqLowFreqBox);
    eqMidFreqAtt  = std::make_unique<ComboAtt> (v, "eqMidFreq", eqMidFreqBox);
    eqHighFreqAtt = std::make_unique<ComboAtt> (v, "eqHighFreq", eqHighFreqBox);
    compAtt       = std::make_unique<ComboAtt> (v, "compType", compBox);
    parRouteAtt   = std::make_unique<ComboAtt> (v, "parCompRoute", parRouteBox);

    sourceBox.onUserPopupOpened = [this]
    {
        sourcePopupWasActive = true;
        sourceGraceTicks = 4;
    };

    sourceBox.onChange = [this]
    {
        if (! isApplyingPreset && (sourceBox.isPopupActive() || sourcePopupWasActive))
        {
            sourcePopupWasActive = false;
            sourceGraceTicks = 0;
            const int srcIdx = sourceBox.getSelectedItemIndex();
            const bool isMonoSource = (srcIdx == 0 || srcIdx == 4 || srcIdx == 6);
            if (auto* pMainSt = audioProcessor.apvts.getParameter ("mainStereo"))
            {
                pMainSt->beginChangeGesture();
                pMainSt->setValueNotifyingHost (isMonoSource ? 0.0f : 1.0f);
                pMainSt->endChangeGesture();
            }
        }
        roomPad.repaint();
    };

    liveFxTimeAtt = std::make_unique<SliderAtt> (v, "liveFxTime", liveFxTimeSlider);
    liveFxTimeSlider.textFromValueFunction = [] (double val) { return juce::String (static_cast<int> (std::round (val))) + " ms"; };
    liveFxTimeSlider.updateText();

    liveFxMixAtt  = std::make_unique<SliderAtt> (v, "liveFxMix", liveFxMixSlider);
    inGainAtt     = std::make_unique<SliderAtt> (v, "inputGain", inGainSlider);
    driveAtt      = std::make_unique<SliderAtt> (v, "consoleDrive", driveSlider);
    mic1GainAtt   = std::make_unique<SliderAtt> (v, "mic1Gain", mic1GainSlider);
    mic2GainAtt   = std::make_unique<SliderAtt> (v, "mic2Gain", mic2GainSlider);
    mic3GainAtt   = std::make_unique<SliderAtt> (v, "mic3Gain", mic3GainSlider);
    mic4GainAtt   = std::make_unique<SliderAtt> (v, "mic4Gain", mic4GainSlider);
    pairWidthAtt  = std::make_unique<SliderAtt> (v, "pairSpread", pairWidthSlider);
    airTailAtt    = std::make_unique<SliderAtt> (v, "roomAirTail", airTailSlider);
    chMixAtt      = std::make_unique<SliderAtt> (v, "chamberMix", chMixSlider);
    chDecayAtt    = std::make_unique<SliderAtt> (v, "chamberDecay", chDecaySlider);
    chPreAtt      = std::make_unique<SliderAtt> (v, "chamberPreDelay", chPreSlider);
    chWidthAtt    = std::make_unique<SliderAtt> (v, "chamberWidth", chWidthSlider);
    eqHpfAtt      = std::make_unique<SliderAtt> (v, "eqHpf", eqHpfSlider);
    eqLowAtt      = std::make_unique<SliderAtt> (v, "eqLow", eqLowSlider);
    eqMidAtt      = std::make_unique<SliderAtt> (v, "eqMid", eqMidSlider);
    eqHighAtt     = std::make_unique<SliderAtt> (v, "eqHigh", eqHighSlider);
    compThreshAtt = std::make_unique<SliderAtt> (v, "compThresh", compThreshSlider);
    compMixAtt    = std::make_unique<SliderAtt> (v, "compMix", compMixSlider);
    parAmtAtt     = std::make_unique<SliderAtt> (v, "parCompAmt", parAmtSlider);
    outGainAtt    = std::make_unique<SliderAtt> (v, "outputGain", outGainSlider);

    updateSoloButtonsUI();
    updateModeVisuals (pMode != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1);
    startTimerHz (12);
}

ShangriLiveStudioEditor::~ShangriLiveStudioEditor()
{
    endLinkedShotgunGesture();
    setLookAndFeel (nullptr);
}

void ShangriLiveStudioEditor::endLinkedShotgunGesture()
{
    if (linkedShotgunPartnerIdx < 0) return;

    const juce::String dstId = "mic" + juce::String (linkedShotgunPartnerIdx + 1) + "Gain";
    if (auto* pDst = audioProcessor.apvts.getParameter (dstId))
        pDst->endChangeGesture();
    linkedShotgunPartnerIdx = -1;
}

void ShangriLiveStudioEditor::timerCallback()
{
    if (! isShowing())
        return;

    if (sourceBox.isPopupActive())
    {
        sourcePopupWasActive = true;
        sourceGraceTicks = 4;
    }
    else if (sourceGraceTicks > 0)
    {
        if (--sourceGraceTicks == 0)
            sourcePopupWasActive = false;
    }

    const bool hqState = hqModeBtn.getToggleState();
    if (hqState != lastHqBtnState)
        updateHqModeButtonText();

    const int modeIdx = pMode != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1;
    if (modeIdx != lastModeIdx)
        updateModeVisuals (modeIdx);

    const auto curIrName = audioProcessor.getLoadedIRName();
    if (curIrName != lastIrName)
    {
        lastIrName = curIrName;
        irNameLbl.setText (lastIrName, juce::dontSendNotification);
    }
}

void ShangriLiveStudioEditor::updateHqModeButtonText()
{
    lastHqBtnState = hqModeBtn.getToggleState();
    hqModeBtn.setButtonText (lastHqBtnState ? "MIXING 2x HQ" : "TRACKING 0ms");
}

void ShangriLiveStudioEditor::updateModeVisuals (int modeIdx)
{
    lastModeIdx = modeIdx;
    const bool isReverb = (modeIdx == 0);
    const float mainAlpha = isReverb ? 0.35f : 1.0f;

    mic1SelBtn.setAlpha (mainAlpha);
    mic1GainSlider.setAlpha (mainAlpha);
    solo1Btn.setAlpha (mainAlpha);
    mainStereoBtn.setAlpha (mainAlpha);

    mic1SelBtn.setEnabled (! isReverb);
    mic1GainSlider.setEnabled (! isReverb);
    solo1Btn.setEnabled (! isReverb);
    mainStereoBtn.setEnabled (! isReverb);

    if (isReverb)
    {
        const auto m = audioProcessor.getSoloMask();
        if ((m & 0x01u) != 0)
        {
            audioProcessor.setSoloMask (static_cast<std::uint8_t> (m & ~0x01u));
            updateSoloButtonsUI();
        }
        if (roomPad.getSelectedStand() == 0)
            roomPad.setSelectedStand (1);
    }
}

void ShangriLiveStudioEditor::updateSoloButtonsUI()
{
    const auto mask = audioProcessor.getSoloMask();
    solo1Btn.setToggleState ((mask & 0x01u) != 0, juce::dontSendNotification);
    solo2Btn.setToggleState ((mask & 0x02u) != 0, juce::dontSendNotification);
    solo3Btn.setToggleState ((mask & 0x04u) != 0, juce::dontSendNotification);
    solo4Btn.setToggleState ((mask & 0x08u) != 0, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::updateSelectedStandButtonsUI (int selIdx)
{
    mic1SelBtn.setToggleState (selIdx == 0, juce::dontSendNotification);
    mic2SelBtn.setToggleState (selIdx == 1, juce::dontSendNotification);
    mic3SelBtn.setToggleState (selIdx == 2, juce::dontSendNotification);
    mic4SelBtn.setToggleState (selIdx == 3, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::applyFactoryPreset (int idx)
{
    const juce::ScopedValueSetter<bool> presetGuard (isApplyingPreset, true);
    sourcePopupWasActive = false;
    sourceGraceTicks = 0;

    auto setParam = [this] (const juce::String& id, float plainVal)
    {
        if (auto* param = audioProcessor.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (plainVal));
    };

    auto setMics = [&] (float x1, float y1, float g1, float x2, float y2, float g2,
                        float x3, float y3, float g3, float x4, float y4, float g4)
    {
        setParam ("mic1X", x1); setParam ("mic1Y", y1); setParam ("mic1Gain", g1);
        setParam ("mic2X", x2); setParam ("mic2Y", y2); setParam ("mic2Gain", g2);
        setParam ("mic3X", x3); setParam ("mic3Y", y3); setParam ("mic3Gain", g3);
        setParam ("mic4X", x4); setParam ("mic4Y", y4); setParam ("mic4Gain", g4);
    };

    audioProcessor.setSoloMask (0);
    updateSoloButtonsUI();
    setParam ("liveFxOn", 0.0f);
    setParam ("liveFxMode", 2.0f);
    setParam ("liveFxTone", 1.0f);
    setParam ("liveFxTime", 92.0f);
    setParam ("liveFxMix", 0.30f);
    setParam ("roomOn", 1.0f);
    setParam ("roomDeMud", 0.0f);
    setParam ("mode", 1.0f);
    setParam ("chainOrder", 0.0f);
    setParam ("phaseAlign", 1.0f);
    setParam ("phaseInvert", 0.0f);
    setParam ("mainStereo", 0.0f);
    setParam ("monitorType", 2.0f);
    setParam ("pairSpread", 1.0f);
    setParam ("roomAirTail", 0.42f);
    setParam ("chamberOn", 0.0f);
    setParam ("chamberType", 1.0f);
    setParam ("chamberMix", 0.16f);
    setParam ("chamberDecay", 0.72f);
    setParam ("chamberPreDelay", 24.0f);
    setParam ("chamberWidth", 1.0f);
    setParam ("parCompOn", 0.0f);
    setParam ("parCompAmt", 0.35f);
    setParam ("parCompRoute", 1.0f);
    setParam ("eqOn", 1.0f);
    setParam ("eqHpf", 20.0f);
    setParam ("eqLowFreq", 1.0f);  setParam ("eqLow", 0.0f);
    setParam ("eqMidFreq", 2.0f);  setParam ("eqMid", 0.0f);
    setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 0.0f);
    setParam ("compOn", 1.0f);
    setParam ("compMix", 1.0f);
    setParam ("compScLink", 1.0f);
    setParam ("compScFilter", 0.0f);
    setParam ("inputGain", 0.0f);
    setParam ("outputGain", 0.0f);

    switch (idx)
    {
        case 0: // 01. Stadium Rock Vocal (Slap + Throw, 350 Hz Clean, Smooth 12k Air, Zero Sibilance)
            setParam ("source", 0.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.36f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 2.0f); setParam ("liveFxTone", 1.0f); setParam ("liveFxTime", 95.0f); setParam ("liveFxMix", 0.32f);
            setMics (0.0f, 0.14f, 1.0f, 0.0f, 0.50f, 0.24f, -0.68f, 0.80f, 0.18f, 0.68f, 0.80f, 0.18f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.18f);
            setParam ("eqHpf", 95.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 0.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.85f); setParam ("compScFilter", 1.0f);
            break;

        case 1: // 02. Venue Club - Intimate Lead Vocal (LA-2A T4B + Tape Slap + 350 Hz Clean)
            setParam ("source", 0.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.32f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 0.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 82.0f); setParam ("liveFxMix", 0.24f);
            setMics (0.0f, 0.12f, 1.02f, -0.20f, 0.46f, 0.20f, -0.52f, 0.74f, 0.10f, 0.52f, 0.74f, 0.10f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.15f);
            setParam ("eqHpf", 90.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -2.0f); setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 1.0f); setParam ("compThresh", -17.0f); setParam ("compMix", 0.90f); setParam ("compScFilter", 1.0f);
            break;

        case 2: // 03. Concert Hall - Epic Arena Vocal (LA-2A T4B + Silky 16k 2x Air + De-Essed Throw)
            setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.40f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 1.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 108.0f); setParam ("liveFxMix", 0.30f);
            setMics (0.0f, 0.16f, 0.96f, 0.0f, 0.54f, 0.30f, -0.72f, 0.82f, 0.24f, 0.72f, 0.82f, 0.24f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.14f); setParam ("chamberPreDelay", 28.0f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.14f);
            setParam ("eqHpf", 85.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.5f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.90f); setParam ("compScFilter", 1.0f);
            break;

        case 3: // 04. Venue - Live Drum Kit Punch (3D Per-Stand Depth + 350 Hz Box Clean + Par Crush)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.12f); setParam ("roomAirTail", 0.36f);
            setMics (0.0f, 0.18f, 0.95f, 0.0f, 0.52f, 0.44f, -0.70f, 0.80f, 0.34f, 0.70f, 0.80f, 0.34f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.28f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.2f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 0.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 0.0f); setParam ("compThresh", -20.0f); setParam ("compMix", 0.85f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.40f);
            break;

        case 4: // 05. Stadium - Massive Arena Drums (65m 3D Depth + 350 Hz Clean + Stage Par Crush)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.22f); setParam ("roomAirTail", 0.54f);
            setMics (0.0f, 0.18f, 0.92f, 0.0f, 0.56f, 0.46f, -0.82f, 0.88f, 0.46f, 0.82f, 0.88f, 0.46f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.26f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -2.2f); setParam ("eqHighFreq", 0.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 0.0f); setParam ("compThresh", -21.0f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.46f);
            break;

        case 5: // 06. Concert Hall - Live Full Band (Neve 1073 + 16 kHz 2x Air + Mastering Tube)
            setParam ("chainOrder", 4.0f); setParam ("source", 2.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.12f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.24f, 0.94f, 0.0f, 0.56f, 0.40f, -0.68f, 0.82f, 0.30f, 0.68f, 0.82f, 0.30f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.16f);
            setParam ("eqHpf", 38.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.2f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 2.0f); setParam ("compThresh", -14.5f); setParam ("compScFilter", 1.0f);
            break;

        case 6: // 07. Venue - Rock Guitar Cab Live (Neve 1.6 kHz Bite + Tape Slap + De-Mud)
            setParam ("chainOrder", 2.0f); setParam ("source", 4.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.32f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 0.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 78.0f); setParam ("liveFxMix", 0.18f);
            setMics (0.06f, 0.14f, 1.02f, -0.32f, 0.48f, 0.28f, -0.58f, 0.74f, 0.16f, 0.58f, 0.74f, 0.16f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.34f);
            setParam ("eqHpf", 80.0f); setParam ("eqMidFreq", 2.0f); setParam ("eqMid", 1.6f); setParam ("eqHighFreq", 0.0f); setParam ("eqHigh", 0.8f);
            setParam ("compType", 0.0f); setParam ("compThresh", -17.5f); setParam ("compMix", 0.80f);
            break;

        case 7: // 08. Stadium - Wide Stereo Guitar Wall (350 Hz Clean + LA-2A T4B + Arena Throw)
            setParam ("chainOrder", 2.0f); setParam ("source", 5.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("pairSpread", 1.24f); setParam ("roomAirTail", 0.46f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 1.0f); setParam ("liveFxTone", 2.0f); setParam ("liveFxTime", 112.0f); setParam ("liveFxMix", 0.26f);
            setMics (0.0f, 0.20f, 0.94f, 0.0f, 0.54f, 0.38f, -0.80f, 0.84f, 0.36f, 0.80f, 0.84f, 0.36f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.24f);
            setParam ("eqHpf", 80.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.5f); setParam ("compScFilter", 1.0f);
            break;

        case 8: // 09. Venue - Live Bass Rig Weight (Pultec 60 Hz + 350 Hz Clean + LA-2A T4B)
            setParam ("chainOrder", 2.0f); setParam ("source", 6.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f); setParam ("roomAirTail", 0.20f);
            setMics (0.0f, 0.14f, 1.04f, -0.24f, 0.46f, 0.18f, -0.48f, 0.72f, 0.0f, 0.48f, 0.72f, 0.0f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.30f);
            setParam ("eqHpf", 32.0f); setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.4f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.5f); setParam ("compScFilter", 1.0f);
            break;

        case 9: // 10. JBL PA Wedge - Stage Re-Mic (SSL Clean + 350 Hz Control)
            setParam ("chainOrder", 2.0f); setParam ("source", 3.0f); setParam ("monitorType", 2.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAirTail", 0.34f);
            setMics (0.0f, 0.20f, 0.96f, 0.0f, 0.52f, 0.36f, -0.64f, 0.78f, 0.26f, 0.64f, 0.78f, 0.26f);
            setParam ("eqType", 3.0f); setParam ("eqTubeModel", 3.0f); setParam ("consoleDrive", 0.16f);
            setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.5f); setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 0.8f);
            setParam ("compType", 0.0f); setParam ("compThresh", -16.0f); setParam ("compMix", 0.75f);
            break;

        case 10: // 11. Pure Parallel Slap & Throw (No Stage + De-Essed Delays + LA-2A T4B)
            setParam ("roomOn", 0.0f); setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 2.0f); setParam ("liveFxTone", 1.0f); setParam ("liveFxTime", 96.0f); setParam ("liveFxMix", 0.38f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.14f);
            setParam ("eqHpf", 85.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.6f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.5f); setParam ("compScFilter", 1.0f);
            break;

        case 11: // 12. Concert Hall - 100% Wet Reverb Bus (Clean Aux Return)
            setParam ("mode", 0.0f); setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.54f);
            setMics (0.0f, 0.18f, 0.0f, 0.0f, 0.52f, 0.60f, -0.78f, 0.84f, 0.60f, 0.78f, 0.84f, 0.60f);
            setParam ("eqOn", 1.0f); setParam ("eqHpf", 145.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.5f); setParam ("compOn", 0.0f);
            break;

        default: break;
    }

    const int finalSrc = pSource != nullptr ? static_cast<int> (pSource->load (std::memory_order_relaxed)) : 0;
    sourceBox.setSelectedItemIndex (finalSrc, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::openIRFileChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Select Concert or Chamber IR (.wav)", juce::File{}, "*.wav;*.aiff;*.aif");
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file.existsAsFile())
        {
            audioProcessor.loadCustomIR (file);
            lastIrName = audioProcessor.getLoadedIRName();
            irNameLbl.setText (lastIrName, juce::dontSendNotification);
            chamberBox.setSelectedItemIndex (4, juce::sendNotification);
        }
    });
}

void ShangriLiveStudioEditor::setupKnob (juce::Slider& slider, juce::Label& label, const juce::String& text)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
    slider.setNumDecimalPlacesToDisplay (2);
    slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffd2deeb));
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, juce::Colour (0xff8fd4ff));
    label.setFont (juce::Font (juce::FontOptions (9.0f).withStyle ("Bold")));
    addAndMakeVisible (label);
}

void ShangriLiveStudioEditor::setupStandKnob (juce::Slider& slider, juce::TextButton& selectBtn, const juce::String& text, int standIdx)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
    slider.setNumDecimalPlacesToDisplay (2);
    slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffd2deeb));
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.onDragStart = [this, standIdx] { roomPad.setSelectedStand (standIdx); };
    addAndMakeVisible (slider);

    selectBtn.setButtonText (text);
    selectBtn.setClickingTogglesState (false);
    selectBtn.onClick = [this, standIdx] { roomPad.setSelectedStand (standIdx); };
    addAndMakeVisible (selectBtn);
}

void ShangriLiveStudioEditor::setupCombo (juce::ComboBox& box, const juce::StringArray& items, juce::Label& label, const juce::String& text)
{
    box.addItemList (items, 1);
    addAndMakeVisible (box);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centredLeft);
    label.setColour (juce::Label::textColourId, juce::Colour (0xffa8b8c9));
    label.setFont (juce::Font (juce::FontOptions (8.9f).withStyle ("Bold")));
    addAndMakeVisible (label);
}

void ShangriLiveStudioEditor::paint (juce::Graphics& g)
{
    const auto& bgImg = assets->getOrCreateEditorBg (getWidth(), getHeight(), stageExpanded);
    g.drawImage (bgImg, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
}

void ShangriLiveStudioEditor::resized()
{
    modeLbl.setBounds       (390, 10, 96, 13);  modeBox.setBounds       (390, 25, 100, 25);
    chainLbl.setBounds      (500, 10, 165, 13); chainBox.setBounds      (500, 25, 176, 25);
    phaseAlignBtn.setBounds (688, 9,  112, 23);
    phaseInvBtn.setBounds   (688, 36, 112, 23);
    vuMeter.setBounds       (812, 6,  312, 56);
    vuModeBtn.setBounds     (1134, 20, 94, 26);

    presetLbl.setBounds     (32,  73, 58,  22);
    presetBox.setBounds     (92,  73, 250, 22);
    snapCenterBtn.setBounds (362, 73, 106, 22);
    link34Btn.setBounds     (476, 73, 86,  22);
    centerSelBtn.setBounds  (570, 73, 92,  22);
    hqModeBtn.setBounds     (896, 73, 132, 22);
    tipsBtn.setBounds       (1038, 73, 74,  22);
    expandStageBtn.setBounds(1120, 73, 110, 22);

    const bool showRacks = ! stageExpanded;
    for (auto* c : std::initializer_list<juce::Component*> {
        &liveFxBtn, &liveFxModeLbl, &liveFxModeBox, &liveFxToneLbl, &liveFxToneBox,
        &liveFxTimeLbl, &liveFxTimeSlider, &liveFxMixLbl, &liveFxMixSlider,
        &sourceLbl, &sourceBox, &monitorLbl, &monitorBox, &roomLbl, &roomBox, &wallsLbl, &wallsBox,
        &eqTubeLbl, &eqTubeBox, &inGainLbl, &inGainSlider, &driveLbl, &driveSlider,
        &chamberOnBtn, &chamberLbl, &chamberBox, &loadIRBtn, &irNameLbl,
        &chMixLbl, &chMixSlider, &chDecayLbl, &chDecaySlider, &chPreLbl, &chPreSlider, &chWidthLbl, &chWidthSlider,
        &eqOnBtn, &eqTypeLbl, &eqTypeBox,
        &eqHpfLbl, &eqHpfSlider, &eqLowLbl, &eqLowSlider, &eqLowFreqBox,
        &eqMidLbl, &eqMidSlider, &eqMidFreqBox, &eqHighLbl, &eqHighSlider, &eqHighFreqBox,
        &compOnBtn, &compLbl, &compBox, &compScLinkBtn, &compScFiltBtn,
        &compThreshLbl, &compThreshSlider, &compMixLbl, &compMixSlider,
        &parCompOnBtn, &parAmtLbl, &parAmtSlider, &parRouteLbl, &parRouteBox,
        &outGainLbl, &outGainSlider
    })
    {
        c->setVisible (showRacks);
    }

    if (stageExpanded)
    {
        roomDeMudBtn.setBounds  (928,  113, 80,  20);
        mainStereoBtn.setBounds (1016, 113, 114, 20);
        roomOnBtn.setBounds     (1138, 113, 86,  20);
        roomPad.setBounds       (36,   138, 1188, 534);

        const int yBtn = 678, yKnb = 698;
        mic1SelBtn.setBounds (130, yBtn, 76, 17); mic1GainSlider.setBounds (134, yKnb, 68, 68); solo1Btn.setBounds (204, yKnb + 18, 22, 22);
        mic2SelBtn.setBounds (310, yBtn, 76, 17); mic2GainSlider.setBounds (314, yKnb, 68, 68); solo2Btn.setBounds (384, yKnb + 18, 22, 22);
        mic3SelBtn.setBounds (490, yBtn, 76, 17); mic3GainSlider.setBounds (494, yKnb, 68, 68); solo3Btn.setBounds (564, yKnb + 18, 22, 22);
        mic4SelBtn.setBounds (670, yBtn, 76, 17); mic4GainSlider.setBounds (674, yKnb, 68, 68); solo4Btn.setBounds (744, yKnb + 18, 22, 22);
        pairWidthLbl.setBounds (840,  yBtn + 2, 96, 13); pairWidthSlider.setBounds (854,  yKnb, 68, 68);
        airTailLbl.setBounds   (1010, yBtn + 2, 96, 13); airTailSlider.setBounds   (1024, yKnb, 68, 68);
        return;
    }

    liveFxBtn.setBounds       (36,  132, 232, 22);
    liveFxModeLbl.setBounds   (36,  158, 112, 12); liveFxModeBox.setBounds    (36,  171, 112, 22);
    liveFxToneLbl.setBounds   (156, 158, 112, 12); liveFxToneBox.setBounds    (156, 171, 112, 22);
    liveFxTimeLbl.setBounds   (46,  198, 92,  12); liveFxTimeSlider.setBounds (56,  211, 70,  68);
    liveFxMixLbl.setBounds    (166, 198, 92,  12); liveFxMixSlider.setBounds  (176, 211, 70,  68);

    sourceLbl.setBounds   (36,  294, 112, 12); sourceBox.setBounds   (36,  307, 112, 22);
    monitorLbl.setBounds  (156, 294, 112, 12); monitorBox.setBounds  (156, 307, 112, 22);
    roomLbl.setBounds     (36,  337, 112, 12); roomBox.setBounds     (36,  350, 112, 22);
    wallsLbl.setBounds    (156, 337, 112, 12); wallsBox.setBounds    (156, 350, 112, 22);

    eqTubeLbl.setBounds   (54,  402, 196, 12); eqTubeBox.setBounds   (54,  415, 196, 22);
    inGainLbl.setBounds   (46,  444, 92,  12); inGainSlider.setBounds (56,  458, 70, 82);
    driveLbl.setBounds    (166, 444, 92,  12); driveSlider.setBounds  (176, 458, 70, 82);

    roomDeMudBtn.setBounds  (640, 113, 80,  20);
    mainStereoBtn.setBounds (728, 113, 114, 20);
    roomOnBtn.setBounds     (850, 113, 86,  20);
    roomPad.setBounds       (304, 136, 632, 326);

    mic1SelBtn.setBounds (308, 467, 72, 16); mic1GainSlider.setBounds (310, 484, 68, 66); solo1Btn.setBounds (379, 501, 20, 20);
    mic2SelBtn.setBounds (414, 467, 72, 16); mic2GainSlider.setBounds (416, 484, 68, 66); solo2Btn.setBounds (485, 501, 20, 20);
    mic3SelBtn.setBounds (520, 467, 72, 16); mic3GainSlider.setBounds (522, 484, 68, 66); solo3Btn.setBounds (591, 501, 20, 20);
    mic4SelBtn.setBounds (626, 467, 72, 16); mic4GainSlider.setBounds (628, 484, 68, 66); solo4Btn.setBounds (697, 501, 20, 20);
    pairWidthLbl.setBounds (728, 469, 98, 13); pairWidthSlider.setBounds (742, 484, 68, 66);
    airTailLbl.setBounds   (834, 469, 98, 13); airTailSlider.setBounds   (848, 484, 68, 66);

    chamberOnBtn.setBounds (1154, 113, 70, 20);
    chamberLbl.setBounds   (972, 140, 160, 13); chamberBox.setBounds (972, 154, 252, 24);
    loadIRBtn.setBounds    (972, 186, 114, 24); irNameLbl.setBounds  (1092, 186, 132, 24);

    chMixLbl.setBounds   (990,  238, 96, 13); chMixSlider.setBounds   (998,  253, 80, 88);
    chDecayLbl.setBounds (1110, 238, 96, 13); chDecaySlider.setBounds (1118, 253, 80, 88);
    chPreLbl.setBounds   (990,  384, 96, 13); chPreSlider.setBounds   (998,  399, 80, 88);
    chWidthLbl.setBounds (1110, 384, 96, 13); chWidthSlider.setBounds (1118, 399, 80, 88);

    eqOnBtn.setBounds       (516, 573, 72, 21);
    eqTypeLbl.setBounds     (38,  596, 80, 12); eqTypeBox.setBounds (124, 594, 210, 21);

    eqHpfLbl.setBounds  (48,  628, 86, 13); eqHpfSlider.setBounds  (54,  642, 74, 82);
    eqLowLbl.setBounds  (184, 628, 86, 13); eqLowSlider.setBounds  (190, 642, 74, 82); eqLowFreqBox.setBounds  (187, 738, 80, 20);
    eqMidLbl.setBounds  (320, 628, 86, 13); eqMidSlider.setBounds  (326, 642, 74, 82); eqMidFreqBox.setBounds  (323, 738, 80, 20);
    eqHighLbl.setBounds (456, 628, 86, 13); eqHighSlider.setBounds (462, 642, 74, 82); eqHighFreqBox.setBounds (459, 738, 80, 20);

    compOnBtn.setBounds     (998, 573, 78, 21);
    compLbl.setBounds       (626, 595, 140, 12); compBox.setBounds       (626, 608, 152, 21);
    compScLinkBtn.setBounds (786, 595, 114, 19);
    compScFiltBtn.setBounds (786, 617, 114, 19);

    compThreshLbl.setBounds (632, 648, 86, 13); compThreshSlider.setBounds (638, 662, 74, 84);
    compMixLbl.setBounds    (762, 648, 86, 13); compMixSlider.setBounds    (768, 662, 74, 84);

    parCompOnBtn.setBounds  (930, 598, 144, 20);
    parAmtLbl.setBounds     (958, 624, 88,  12); parAmtSlider.setBounds (966, 637, 72, 78);
    parRouteLbl.setBounds   (934, 722, 136, 12); parRouteBox.setBounds  (934, 735, 136, 21);

    outGainLbl.setBounds    (1124, 636, 88, 13); outGainSlider.setBounds (1130, 650, 76, 94);
}
