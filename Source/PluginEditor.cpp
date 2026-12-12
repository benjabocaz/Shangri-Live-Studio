#include "PluginEditor.h"
#include <queue>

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

    // Recorte inteligente para los nuevos assets (PA Line Array, FRFR Guitar Blanco, FRFR Bass, Line/DI):
    // 1. Si el PNG ya trae transparencia nativa en las esquinas -> la respeta intacta y recorta bordes vacios.
    // 2. Si viene con fondo verde -> usa removeGreenScreen.
    // 3. Si viene con fondo uniforme blanco o negro (ej. exportado JPG) -> flood-fill BFS solo desde los
    //    bordes exteriores para jamas morder el gabinete blanco ni las rejillas oscuras interiores!
    void prepareSmartSourceCutout (juce::Image& img)
    {
        if (! img.isValid()) return;

        juce::Image argb = img.convertedToFormat (juce::Image::ARGB);
        const int w = argb.getWidth();
        const int h = argb.getHeight();
        if (w < 4 || h < 4) { img = argb; return; }

        bool alreadyTransparent = false;
        bool isGreenBg = false;
        int bgR = 255, bgG = 255, bgB = 255;

        {
            juce::Image::BitmapData data (argb, juce::Image::BitmapData::readOnly);
            const auto c0 = data.getPixelColour (0, 0);
            const auto c1 = data.getPixelColour (w - 1, 0);
            const auto c2 = data.getPixelColour (0, h - 1);
            const auto c3 = data.getPixelColour (w - 1, h - 1);

            if (c0.getAlpha() < 24 && c1.getAlpha() < 24 && c2.getAlpha() < 24 && c3.getAlpha() < 24)
                alreadyTransparent = true;

            bgR = (static_cast<int> (c0.getRed())   + c1.getRed()   + c2.getRed()   + c3.getRed())   / 4;
            bgG = (static_cast<int> (c0.getGreen()) + c1.getGreen() + c2.getGreen() + c3.getGreen()) / 4;
            bgB = (static_cast<int> (c0.getBlue())  + c1.getBlue()  + c2.getBlue()  + c3.getBlue())  / 4;

            if (! alreadyTransparent && bgG > 90 && (bgG - std::max (bgR, bgB)) > 32)
                isGreenBg = true;
        }

        if (isGreenBg)
        {
            removeGreenScreen (argb, false);
        }
        else if (! alreadyTransparent)
        {
            // Flood-fill BFS estrictamente conectado a los bordes exteriores (tolera sombras suaves sin morder la caja)
            juce::Image::BitmapData data (argb, juce::Image::BitmapData::readWrite);
            std::vector<std::uint8_t> visited (static_cast<size_t> (w * h), 0);
            std::queue<int> q;

            auto isBgLike = [&] (int x, int y) noexcept -> bool
            {
                const auto px = data.getPixelColour (x, y);
                const int dr = std::abs (static_cast<int> (px.getRed())   - bgR);
                const int dg = std::abs (static_cast<int> (px.getGreen()) - bgG);
                const int db = std::abs (static_cast<int> (px.getBlue())  - bgB);
                return (dr + dg + db) <= 46;
            };

            auto pushIfBg = [&] (int x, int y)
            {
                const int idx = y * w + x;
                if (! visited[static_cast<size_t> (idx)] && isBgLike (x, y))
                {
                    visited[static_cast<size_t> (idx)] = 1;
                    q.push (idx);
                }
            };

            for (int x = 0; x < w; ++x) { pushIfBg (x, 0); pushIfBg (x, h - 1); }
            for (int y = 0; y < h; ++y) { pushIfBg (0, y); pushIfBg (w - 1, y); }

            while (! q.empty())
            {
                const int idx = q.front();
                q.pop();
                const int x = idx % w;
                const int y = idx / w;
                data.setPixelColour (x, y, juce::Colour (0x00000000));

                if (x > 0)     pushIfBg (x - 1, y);
                if (x + 1 < w) pushIfBg (x + 1, y);
                if (y > 0)     pushIfBg (x, y - 1);
                if (y + 1 < h) pushIfBg (x, y + 1);
            }

            // Anti-aliasing suave de 1 px en el borde del objeto recortado
            for (int y = 1; y < h - 1; ++y)
            {
                for (int x = 1; x < w - 1; ++x)
                {
                    const size_t idx = static_cast<size_t> (y * w + x);
                    if (visited[idx]) continue;
                    const int bgNeighbors = static_cast<int> (visited[idx - 1]) + static_cast<int> (visited[idx + 1])
                                          + static_cast<int> (visited[idx - static_cast<size_t> (w)])
                                          + static_cast<int> (visited[idx + static_cast<size_t> (w)]);
                    if (bgNeighbors > 0)
                    {
                        const auto px = data.getPixelColour (x, y);
                        const int dr = std::abs (static_cast<int> (px.getRed())   - bgR);
                        const int dg = std::abs (static_cast<int> (px.getGreen()) - bgG);
                        const int db = std::abs (static_cast<int> (px.getBlue())  - bgB);
                        const int diff = dr + dg + db;
                        if (diff < 88)
                        {
                            const float a = std::clamp ((static_cast<float> (diff) - 36.0f) / 52.0f, 0.0f, 1.0f);
                            data.setPixelColour (x, y, px.withMultipliedAlpha (a));
                        }
                    }
                }
            }
        }

        // Recorte limpio de bordes 100% transparentes para apoyo exacto sobre el piso del escenario
        int minX = w, minY = h, maxX = -1, maxY = -1;
        {
            juce::Image::BitmapData data (argb, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (data.getPixelColour (x, y).getAlpha() > 14)
                    {
                        if (x < minX) minX = x;
                        if (x > maxX) maxX = x;
                        if (y < minY) minY = y;
                        if (y > maxY) maxY = y;
                    }
                }
            }
        }

        if (maxX >= minX && maxY >= minY)
        {
            const int cw = maxX - minX + 1;
            const int ch = maxY - minY + 1;
            img = argb.getClippedImage ({ minX, minY, cw, ch }).createCopy();
        }
        else
        {
            img = argb;
        }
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


    // Pre-hornea una silueta holografica verde-menta para atriles en movimiento (1 vez al cargar = 0% GPU extra!)
    juce::Image makeMintHologramCopy (const juce::Image& src)
    {
        if (! src.isValid()) return {};
        juce::Image argb = src.convertedToFormat (juce::Image::ARGB).createCopy();
        const int w = argb.getWidth();
        const int h = argb.getHeight();
        juce::Image::BitmapData data (argb, juce::Image::BitmapData::readWrite);

        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const auto px = data.getPixelColour (x, y);
                const auto a  = px.getAlpha();
                if (a < 6) continue;

                const float lum = (0.299f * px.getRed() + 0.587f * px.getGreen() + 0.114f * px.getBlue()) / 255.0f;
                const float boost = std::clamp (0.28f + 0.88f * std::pow (lum, 0.72f), 0.0f, 1.0f);
                const auto rCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (boost * 138.0f + 18.0f)), 0, 255));
                const auto gCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (boost * 238.0f + 24.0f)), 0, 255));
                const auto bCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (boost * 204.0f + 22.0f)), 0, 255));
                data.setPixelColour (x, y, juce::Colour::fromRGBA (rCol, gCol, bCol, a));
            }
        }
        return argb;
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
        if (roomIdx == 1) // Concert Hall
            return { 0.71f, 0.92f, 0.23f, 0.40f, 0.52f, 0.92f };

        if (roomIdx == 2) // Stadium
            return { 0.60f, 0.96f, 0.32f, 0.41f, 0.48f, 1.18f };

        return { 0.69f, 0.96f, 0.25f, 0.41f, 0.68f, 1.16f };
    }
}

//==============================================================================
// SharedLiveAssets (1 copia en RAM para todas las instancias abiertas)
//==============================================================================
juce::Image SharedLiveAssets::loadBinaryResourceImage (int resIdx)
{
#if HAS_CUSTOM_ASSETS
    if (resIdx < 0 || resIdx >= BinaryData::namedResourceListSize)
        return {};
    int dataSize = 0;
    if (const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[resIdx], dataSize))
        return juce::ImageFileFormat::loadFrom (data, static_cast<size_t> (dataSize));
#else
    (void) resIdx;
#endif
    return {};
}

SharedLiveAssets::SharedLiveAssets()
{
#if HAS_CUSTOM_ASSETS
    // Escaneo instantaneo (<0.05 ms): decodifica solo chasis/neon/mics siempre visibles;
    // los 3 recintos (1400x700) y 11 fuentes se decodifican bajo demanda (Lazy Loading)!
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const juce::String resName (BinaryData::namedResourceList[i]);

        if (resName.containsIgnoreCase ("neon_shangrilive"))
        {
            if (auto img = loadBinaryResourceImage (i); img.isValid())
            {
                auto n = fitImageToMax (img, 900, 200);
                removeBlackBackground (n);
                neonTitleImg = n;
            }
        }
        else if (resName.containsIgnoreCase ("room_stadium"))
            venueResIdx[2] = i;
        else if (resName.containsIgnoreCase ("room_concert"))
            venueResIdx[1] = i;
        else if (resName.containsIgnoreCase ("room_venue"))
            venueResIdx[0] = i;
        else if (resName.containsIgnoreCase ("chassis_metal"))
            chassisResIdx = i;
        else if (resName.containsIgnoreCase ("chassis") && chassisResIdx < 0)
            chassisResIdx = i;
        else if (resName.containsIgnoreCase ("pa_linearray") || resName.containsIgnoreCase ("linearray"))
            paLineArrayResIdx = i;
        else if (resName.containsIgnoreCase ("frfr_guitar"))
            frfrGuitarResIdx = i;
        else if (resName.containsIgnoreCase ("frfr_bass"))
            frfrBassResIdx = i;
        else if (resName.containsIgnoreCase ("line_mono") || resName.containsIgnoreCase ("line_direct"))
            lineDirectResIdx = i;
        else if (resName.containsIgnoreCase ("src_vocals"))        sourceResIdx[0] = i;
        else if (resName.containsIgnoreCase ("src_drums"))         sourceResIdx[1] = i;
        else if (resName.containsIgnoreCase ("src_ensemble"))      sourceResIdx[2] = i;
        else if (resName.containsIgnoreCase ("src_monitors"))      sourceResIdx[3] = i;
        else if (resName.containsIgnoreCase ("src_guitar_mono"))   sourceResIdx[4] = i;
        else if (resName.containsIgnoreCase ("src_guitar_stereo")) sourceResIdx[5] = i;
        else if (resName.containsIgnoreCase ("src_bass"))          sourceResIdx[6] = i;
        else if (resName.containsIgnoreCase ("mic_stage_close"))
        {
            if (auto img = loadBinaryResourceImage (i); img.isValid())
            { auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[0] = m; }
        }
        else if (resName.containsIgnoreCase ("mic_foh_pair"))
        {
            if (auto img = loadBinaryResourceImage (i); img.isValid())
            { auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[1] = m; }
        }
        else if (resName.containsIgnoreCase ("mic_shotgun_l"))
        {
            if (auto img = loadBinaryResourceImage (i); img.isValid())
            { auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[2] = m; }
        }
        else if (resName.containsIgnoreCase ("mic_shotgun_r"))
        {
            if (auto img = loadBinaryResourceImage (i); img.isValid())
            { auto m = fitImageToMax (img, 460, 460); removeGreenScreen (m, false); micImgs[3] = m; }
        }
    }
#endif
}

juce::Image SharedLiveAssets::loadChassisTemp() const
{
    if (chassisResIdx >= 0)
        if (auto img = loadBinaryResourceImage (chassisResIdx); img.isValid())
            return fitImageToMax (img, 1600, 1000);
    return {};
}

juce::Image SharedLiveAssets::loadVenueRawTemp (int roomIdx) const
{
    const auto slot = static_cast<size_t> (std::clamp (roomIdx, 0, 2));
    if (venueResIdx[slot] >= 0)
    {
        if (auto img = loadBinaryResourceImage (venueResIdx[slot]); img.isValid())
            return fitImageToMax (img, 1400, 700);
    }
    return {};
}

const juce::Image& SharedLiveAssets::getMicHoloImage (int idx)
{
    const auto u = static_cast<size_t> (std::clamp (idx, 0, 3));
    if (! micHoloImgs[u].isValid() && micImgs[u].isValid())
        micHoloImgs[u] = makeMintHologramCopy (micImgs[u]);
    return micHoloImgs[u];
}

const juce::Image& SharedLiveAssets::getSourceImage (int idx)
{
    const auto u = static_cast<size_t> (std::clamp (idx, 0, 6));
    if (! sourceImgs[u].isValid() && sourceResIdx[u] >= 0)
    {
        if (auto img = loadBinaryResourceImage (sourceResIdx[u]); img.isValid())
        {
            const int maxD = (u < 4) ? 520 : 480;
            auto s = fitImageToMax (img, maxD, maxD);
            removeGreenScreen (s, u == 5);
            sourceImgs[u] = s;
        }
    }
    return sourceImgs[u];
}

const juce::Image& SharedLiveAssets::getPaLineArrayImage()
{
    if (! paLineArrayImg.isValid() && paLineArrayResIdx >= 0)
    {
        if (auto img = loadBinaryResourceImage (paLineArrayResIdx); img.isValid())
        {
            auto s = fitImageToMax (img, 640, 560);
            prepareSmartSourceCutout (s);
            paLineArrayImg = s;
        }
    }
    return paLineArrayImg;
}

const juce::Image& SharedLiveAssets::getFrfrGuitarImage()
{
    if (! frfrGuitarImg.isValid() && frfrGuitarResIdx >= 0)
    {
        if (auto img = loadBinaryResourceImage (frfrGuitarResIdx); img.isValid())
        {
            auto s = fitImageToMax (img, 480, 480);
            prepareSmartSourceCutout (s);
            frfrGuitarImg = s;
        }
    }
    return frfrGuitarImg;
}

const juce::Image& SharedLiveAssets::getFrfrBassImage()
{
    if (! frfrBassImg.isValid() && frfrBassResIdx >= 0)
    {
        if (auto img = loadBinaryResourceImage (frfrBassResIdx); img.isValid())
        {
            auto s = fitImageToMax (img, 480, 480);
            prepareSmartSourceCutout (s);
            frfrBassImg = s;
        }
    }
    return frfrBassImg;
}

const juce::Image& SharedLiveAssets::getLineDirectImage()
{
    if (! lineDirectImg.isValid() && lineDirectResIdx >= 0)
    {
        if (auto img = loadBinaryResourceImage (lineDirectResIdx); img.isValid())
        {
            auto s = fitImageToMax (img, 480, 360);
            prepareSmartSourceCutout (s);
            lineDirectImg = s;
        }
    }
    return lineDirectImg;
}

const juce::Image& SharedLiveAssets::getOrCreateKnobCapCache (int diameterPx, LiveKnobStyle style)
{
    const int d = std::clamp (diameterPx, 16, 160);
    const auto key = std::make_pair (d, static_cast<int> (style));
    auto it = knobCapCache.find (key);
    if (it != knobCapCache.end())
        return it->second;

    constexpr int scale = 2;
    const int pad = 6 * scale;
    const int imgSize = d * scale + pad * 2;
    juce::Image img (juce::Image::ARGB, imgSize, imgSize, true);

    const float cx = static_cast<float> (imgSize) * 0.5f;
    const float cy = static_cast<float> (imgSize) * 0.5f;
    const float R  = static_cast<float> (d * scale) * 0.5f;
    const float capRatio = (style == LiveKnobStyle::EqInnerSteel) ? 0.78f
                         : ((style == LiveKnobStyle::CompGraphite || style == LiveKnobStyle::MotionMint) ? 0.73f : 0.70f);
    const float capR = R * capRatio;

    // Paleta FOH Touring por zona (acero cepillado, grafito mate, azul-acero, ambar-naranja 360)
    juce::Colour skirtTop (0xff3c4450), skirtBot (0xff0e1117), outerRim (0xff6e7c8f), innerRim (0xffb8c7d9);
    float rTint = 178.0f, gTint = 198.0f, bTint = 222.0f;
    float baseLum = 0.50f, specAmp = 0.26f;
    bool drawKnurling = false;

    if (style == LiveKnobStyle::CompGraphite)
    {
        skirtTop = juce::Colour (0xff3c424a);
        skirtBot = juce::Colour (0xff0d1014);
        outerRim = juce::Colour (0xff78828e);
        innerRim = juce::Colour (0xffaab4c0);
        rTint = 148.0f; gTint = 158.0f; bTint = 170.0f;
        baseLum = 0.42f; specAmp = 0.25f;
        drawKnurling = true;
    }
    else if (style == LiveKnobStyle::ChamberCyan)
    {
        skirtTop = juce::Colour (0xff273f54);
        skirtBot = juce::Colour (0xff0a131c);
        outerRim = juce::Colour (0xff5ca8d6);
        innerRim = juce::Colour (0xff96d4f5);
        rTint = 148.0f; gTint = 198.0f; bTint = 236.0f;
        baseLum = 0.48f; specAmp = 0.29f;
        drawKnurling = true;
    }
    else if (style == LiveKnobStyle::EqInnerSteel)
    {
        skirtTop = juce::Colour (0xff48515e);
        skirtBot = juce::Colour (0xff14181f);
        outerRim = juce::Colour (0xff8a99ad);
        innerRim = juce::Colour (0xffcfe0f2);
        rTint = 192.0f; gTint = 208.0f; bTint = 228.0f;
        baseLum = 0.54f; specAmp = 0.26f;
    }
    else if (style == LiveKnobStyle::MotionMint)
    {
        skirtTop = juce::Colour (0xff233d3a);
        skirtBot = juce::Colour (0xff0b1514);
        outerRim = juce::Colour (0xff4ee0b8);
        innerRim = juce::Colour (0xff9ef2db);
        rTint = 142.0f; gTint = 224.0f; bTint = 204.0f;
        baseLum = 0.46f; specAmp = 0.28f;
        drawKnurling = true;
    }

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

        juce::ColourGradient skirt (skirtTop, cx - R * 0.55f, cy - R * 0.55f,
                                    skirtBot, cx + R * 0.65f, cy + R * 0.65f, true);
        g.setGradientFill (skirt);
        g.fillEllipse (cx - R, cy - R, R * 2.0f, R * 2.0f);

        if (drawKnurling)
        {
            constexpr int numFlutes = 28;
            for (int f = 0; f < numFlutes; ++f)
            {
                const float ang = static_cast<float> (f) * (juce::MathConstants<float>::twoPi / static_cast<float> (numFlutes));
                const float cs = std::cos (ang), sn = std::sin (ang);
                const bool brightSide = (std::cos (ang + 2.35f) > 0.0f);
                g.setColour (brightSide ? juce::Colours::white.withAlpha (0.14f) : juce::Colours::black.withAlpha (0.36f));
                g.drawLine (cx + cs * (capR + 1.0f), cy + sn * (capR + 1.0f),
                            cx + cs * (R - 1.5f),    cy + sn * (R - 1.5f), 1.6f);
            }
        }

        g.setColour (outerRim.withAlpha (0.70f));
        g.drawEllipse (cx - R + 1.0f, cy - R + 1.0f, R * 2.0f - 2.0f, R * 2.0f - 2.0f, 1.5f);
    }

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

                float lum = baseLum + specAmp * c2 + 0.10f * c1 + rings;
                if (rNorm > 0.88f)
                    lum += (rNorm - 0.88f) * 1.25f * (0.4f + 0.6f * std::max (0.0f, c1));

                lum = std::clamp (lum, 0.16f, 0.94f);

                const auto rCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * rTint)), 0, 255));
                const auto gCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * gTint)), 0, 255));
                const auto bCol = static_cast<juce::uint8> (std::clamp (static_cast<int> (std::round (lum * bTint)), 0, 255));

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
        g.setColour (innerRim.withAlpha (0.72f));
        g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.5f);
    }

    auto res = knobCapCache.emplace (key, std::move (img));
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

const juce::Image& SharedLiveAssets::getOrCreateEditorBg (int width, int height, LiveViewMode viewMode)
{
    const int w = std::max (1, width);
    const int h = std::max (1, height);

    juce::Image& target = (viewMode == LiveViewMode::Rack)  ? bgRack
                        : (viewMode == LiveViewMode::Stage) ? bgExpanded
                                                            : bgNormal;
    int& cachedW = (viewMode == LiveViewMode::Rack)  ? bgRackW
                 : (viewMode == LiveViewMode::Stage) ? bgExpW
                                                     : bgNormW;
    int& cachedH = (viewMode == LiveViewMode::Rack)  ? bgRackH
                 : (viewMode == LiveViewMode::Stage) ? bgExpH
                                                     : bgNormH;

    if (target.isValid() && cachedW == w && cachedH == h)
        return target;

    constexpr int retinaScale = 2;
    target = juce::Image (juce::Image::RGB, w * retinaScale, h * retinaScale, true);
    juce::Graphics g (target);
    g.addTransform (juce::AffineTransform::scale (static_cast<float> (retinaScale)));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);

    juce::Rectangle<int> bounds (0, 0, w, h);

    if (auto chassisImg = loadChassisTemp(); chassisImg.isValid())
    {
        g.drawImage (chassisImg, bounds.toFloat(), juce::RectanglePlacement::fillDestination);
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
        const juce::Rectangle<float> neonRect (static_cast<float> (header.getX()) + 14.0f,
                                               static_cast<float> (header.getY()) + 11.0f,
                                               348.0f, 46.0f);
        g.drawImage (neonTitleImg, neonRect,
                     juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);
    }
    else
    {
        g.setColour (juce::Colour (0xfff0f6fc));
        g.setFont (juce::Font (juce::FontOptions (22.0f).withStyle ("Bold")));
        g.drawText ("SHANGRI-LIVE STUDIO", header.reduced (14, 18), juce::Justification::centredLeft);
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

        if (title.isNotEmpty())
        {
            g.setColour (juce::Colour (0xff7fd4ff));
            g.setFont (juce::Font (juce::FontOptions (10.2f).withStyle ("Bold")));
            g.drawText (title, r.reduced (18, 5).removeFromTop (16), juce::Justification::centredLeft);
        }
    };

    if (viewMode == LiveViewMode::Rack)
    {
        // Modo Rack Touring Metal (1260x470): 5 modulos amplios con EQ hardware al centro!
        drawPanel ({ 24,   108, 178, 350 }, "PREAMP & LIVE FX");
        drawPanel ({ 210,  108, 496, 350 }, "FOH CONSOLE EQ (MAIN)");
        drawPanel ({ 714,  108, 192, 350 }, "DYNAMICS");
        drawPanel ({ 914,  108, 190, 350 }, "CHAMBERS & 360");
        drawPanel ({ 1112, 108, 124, 350 }, "MASTER");
    }
    else if (viewMode == LiveViewMode::Stage)
    {
        drawPanel ({ 24, 108, 1212, 668 }, "LIVE VENUE 3D STAGE");
    }
    else
    {
        drawPanel ({ 24,   108, 256, 450 }, "LIVE CONCERT FX & VENUE");
        drawPanel ({ 292,  108, 656, 450 }, "LIVE VENUE 3D STAGE");
        drawPanel ({ 960,  108, 276, 450 }, ""); // Header ocupado por pestanas [ECHO CHAMBERS] | [360 MOTION]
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
    if (r == 2)
    {
        activeRoom = loadVenueRawTemp (2);
        if (! activeRoom.isValid()) activeRoom = loadVenueRawTemp (0);
    }
    else if (r == 1)
    {
        activeRoom = loadVenueRawTemp (1);
        if (! activeRoom.isValid()) activeRoom = loadVenueRawTemp (0);
    }
    else
    {
        activeRoom = loadVenueRawTemp (0);
        if (! activeRoom.isValid()) activeRoom = loadVenueRawTemp (1);
    }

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
// TouringMetalLookAndFeel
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
                                                juce::Slider& slider)
{
    const auto style = static_cast<LiveKnobStyle> (
        static_cast<int> (slider.getProperties().getWithDefault ("knobStyle", 0)));

    auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                          static_cast<float> (width), static_cast<float> (height)).reduced (7.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float cx = bounds.getCentreX();
    const float cy = bounds.getCentreY();
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    const juce::Colour litCol = (style == LiveKnobStyle::MotionMint)  ? juce::Colour (0xff4ee0b8)
                              : (style == LiveKnobStyle::CompGraphite) ? juce::Colour (0xffc2cedb)
                              : (style == LiveKnobStyle::ChamberCyan)  ? juce::Colour (0xff78dcff)
                                                                       : juce::Colour (0xff64c2f5);
    const juce::Colour dimCol = (style == LiveKnobStyle::MotionMint)  ? juce::Colour (0xff2b4742)
                                                                       : juce::Colour (0xff3c4552);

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
        g.setColour (lit ? litCol : dimCol);
        g.fillEllipse (tx - dotR, ty - dotR, dotR * 2.0f, dotR * 2.0f);
    }

    const int diamInt = std::max (16, static_cast<int> (std::round (radius * 2.0f)));
    const auto& capImg = assets->getOrCreateKnobCapCache (diamInt, style);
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
    g.setColour (style == LiveKnobStyle::MotionMint ? juce::Colour (0xffe8fff8) : juce::Colour (0xfff2f8ff));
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
    const bool isKeycap = static_cast<bool> (button.getProperties().getWithDefault ("consoleKeycap", false));

    if (isKeycap)
    {
        const bool lit = toggled || isDown;
        g.setColour (lit ? juce::Colour (0xff16292d) : (isHighlighted ? juce::Colour (0xff1d2733) : juce::Colour (0xff121820)));
        g.fillRoundedRectangle (area, 3.5f);
        g.setColour (lit ? juce::Colour (0xff4ee0b8) : (isHighlighted ? juce::Colour (0xff566b82) : juce::Colour (0xff313f50)));
        g.drawRoundedRectangle (area, 3.5f, lit ? 1.25f : 0.85f);

        const float ledW = std::min (area.getWidth() * 0.56f, 24.0f);
        const juce::Rectangle<float> ledBar (area.getCentreX() - ledW * 0.5f, area.getY() + 2.0f, ledW, 1.9f);
        if (lit)
        {
            g.setColour (juce::Colour (0xff4ee0b8).withAlpha (0.34f));
            g.fillRoundedRectangle (ledBar.expanded (1.8f, 0.9f), 1.4f);
            g.setColour (juce::Colour (0xff78f5d2));
        }
        else
        {
            g.setColour (juce::Colour (0xff263240));
        }
        g.fillRoundedRectangle (ledBar, 1.0f);
        return;
    }

    const bool isMint = static_cast<bool> (button.getProperties().getWithDefault ("mintAccent", false));
    const juce::Colour onCol  = isMint ? juce::Colour (0xff3ec9a7) : juce::Colour (0xff4ea8de);
    const juce::Colour rimCol = isMint ? juce::Colour (0xff5fe3c0) : juce::Colour (0xff6b8099);

    g.setColour (isDown || toggled ? onCol
                                   : (isHighlighted ? juce::Colour (0xff2b3440) : juce::Colour (0xff1a2028)));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (rimCol);
    g.drawRoundedRectangle (area, 4.0f, 1.1f);
}

void TouringMetalLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                                bool isHighlighted, bool)
{
    auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool isOn = button.getToggleState();
    const bool isMint = static_cast<bool> (button.getProperties().getWithDefault ("mintAccent", false));

    const juce::Colour bgOn  = isMint ? juce::Colour (0xff142d2a) : juce::Colour (0xff1b2c3b);
    const juce::Colour rimOn = isMint ? juce::Colour (0xff4ee0b8) : juce::Colour (0xff5cb8ed);
    const juce::Colour ledOn = isMint ? juce::Colour (0xff78f5d2) : juce::Colour (0xff80dfff);

    g.setColour (isOn ? bgOn : (isHighlighted ? juce::Colour (0xff222831) : juce::Colour (0xff14181e)));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (isOn ? rimOn : juce::Colour (0xff3f4a59));
    g.drawRoundedRectangle (area, 4.0f, isOn ? 1.4f : 1.0f);

    const float ledR = 3.5f;
    const float ledX = area.getX() + 8.5f;
    const float ledY = area.getCentreY();

    if (isOn)
    {
        g.setColour (ledOn.withAlpha (0.38f));
        g.fillEllipse (ledX - ledR * 1.8f, ledY - ledR * 1.8f, ledR * 3.6f, ledR * 3.6f);
        g.setColour (ledOn);
    }
    else
    {
        g.setColour (juce::Colour (0xff313945));
    }
    g.fillEllipse (ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f);

    g.setColour (isOn ? juce::Colour (0xfff0f7ff) : juce::Colour (0xff8b98a8));
    g.setFont (juce::Font (juce::FontOptions (8.9f).withStyle ("Bold")));
    g.drawText (button.getButtonText(), area.withTrimmedLeft (15.0f).reduced (2.0f, 0.0f), juce::Justification::centredLeft);
}

//==============================================================================
// LivePanelTabButton
//==============================================================================
//==============================================================================
// LiveMiniIconButton (Flechas vectoriales nitidas <, >, Undo, Redo en Touring Metal)
//==============================================================================
void LiveMiniIconButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    const bool en = isEnabled();

    g.setColour (isDown ? juce::Colour (0xff4ea9de)
                        : (isOver && en ? juce::Colour (0xff24303e) : juce::Colour (0xff151c26)));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (en ? juce::Colour (0xff5cb8ed) : juce::Colour (0xff364556));
    g.drawRoundedRectangle (area, 4.0f, 1.0f);

    const float cx = area.getCentreX();
    const float cy = area.getCentreY();
    const juce::Colour col = isDown ? juce::Colour (0xff0b1017)
                                    : (en ? juce::Colour (0xffe8f3fc) : juce::Colour (0xff5c6d80));
    g.setColour (col);

    if (iconType == IconType::Prev || iconType == IconType::Next)
    {
        const float dir = (iconType == IconType::Next) ? 1.0f : -1.0f;
        juce::Path tri;
        tri.addTriangle (cx - dir * 3.0f, cy - 4.0f,
                         cx - dir * 3.0f, cy + 4.0f,
                         cx + dir * 3.8f, cy);
        g.fillPath (tri);
    }
    else
    {
        const bool isUndo = (iconType == IconType::Undo);
        juce::Path arc;
        if (isUndo)
        {
            arc.startNewSubPath (cx - 4.2f, cy - 1.4f);
            arc.quadraticTo     (cx + 0.8f, cy - 5.2f, cx + 4.4f, cy - 0.6f);
            arc.quadraticTo     (cx + 5.2f, cy + 3.4f, cx + 0.5f, cy + 4.0f);
            g.strokePath (arc, juce::PathStrokeType (1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            juce::Path tip;
            tip.startNewSubPath (cx - 4.8f, cy - 4.8f);
            tip.lineTo          (cx - 5.2f, cy - 0.8f);
            tip.lineTo          (cx - 1.0f, cy - 0.8f);
            g.strokePath (tip, juce::PathStrokeType (1.40f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        else
        {
            arc.startNewSubPath (cx + 4.2f, cy - 1.4f);
            arc.quadraticTo     (cx - 0.8f, cy - 5.2f, cx - 4.4f, cy - 0.6f);
            arc.quadraticTo     (cx - 5.2f, cy + 3.4f, cx - 0.5f, cy + 4.0f);
            g.strokePath (arc, juce::PathStrokeType (1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            juce::Path tip;
            tip.startNewSubPath (cx + 4.8f, cy - 4.8f);
            tip.lineTo          (cx + 5.2f, cy - 0.8f);
            tip.lineTo          (cx + 1.0f, cy - 0.8f);
            g.strokePath (tip, juce::PathStrokeType (1.40f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
    }
}

void LivePanelTabButton::paintButton (juce::Graphics& g, bool isOver, bool)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool compact = (r.getWidth() < 80.0f);
    g.setColour (selected ? juce::Colour (0xff1b232e) : (isOver ? juce::Colour (0xff171e27) : juce::Colour (0xff0e1319)));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (selected ? accent : juce::Colour (0xff3a4657));
    g.drawRoundedRectangle (r, 4.0f, selected ? 1.4f : 0.9f);

    const float ledR = compact ? 2.7f : 3.3f;
    const float ledX = r.getX() + (compact ? 7.0f : 10.0f);
    const float ledY = r.getCentreY();
    if (moduleActive)
    {
        g.setColour (accent.withAlpha (0.42f));
        g.fillEllipse (ledX - ledR * 1.9f, ledY - ledR * 1.9f, ledR * 3.8f, ledR * 3.8f);
        g.setColour (accent.brighter (0.3f));
    }
    else
    {
        g.setColour (juce::Colour (0xff35404f));
    }
    g.fillEllipse (ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f);

    g.setColour (selected ? juce::Colour (0xfff0f6fc) : juce::Colour (0xff8c9db0));
    g.setFont (juce::Font (juce::FontOptions (compact ? 8.2f : 9.2f).withStyle ("Bold")));
    g.drawText (getName(), r.withTrimmedLeft (compact ? 11.5f : 16.0f), juce::Justification::centred);
}

//==============================================================================
// LiveAnalogHpfKnob (Hardware HPF FOH en acero cepillado, 420px)
//==============================================================================
LiveAnalogHpfKnob::LiveAnalogHpfKnob (juce::AudioProcessorValueTreeState& apvtsRef)
{
    rebindParameter (apvtsRef, "eqHpf");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void LiveAnalogHpfKnob::rebindParameter (juce::AudioProcessorValueTreeState& apvtsRef, const juce::String& paramId)
{
    hpfAtt.reset();
    if (auto* p = apvtsRef.getParameter (paramId))
    {
        hpfAtt = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            currentHz = std::clamp (v, 20.0f, 300.0f);
            repaint();
        });
        hpfAtt->sendInitialUpdate();
    }
}

float LiveAnalogHpfKnob::valueToAngle (float hz) const noexcept
{
    constexpr float startA = -2.3561945f;
    constexpr float endA   =  2.3561945f;
    const float norm = std::clamp ((hz - 20.0f) / 280.0f, 0.0f, 1.0f);
    return startA + norm * (endA - startA);
}

void LiveAnalogHpfKnob::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff8fd4ff));
    g.setFont (juce::Font (juce::FontOptions (9.2f).withStyle ("Bold")));
    g.drawText ("HPF", b.removeFromTop (14.0f), juce::Justification::centred);

    auto readoutArea = b.removeFromBottom (18.0f);
    const float cx = b.getCentreX();
    const float cy = b.getCentreY() + 2.0f;
    const bool compact = (getWidth() < 126);
    const float outerR = compact ? 28.5f : 32.0f;

    struct Mark { float hz; const char* lbl; };
    static constexpr std::array<Mark, 5> marks {{
        { 20.0f,  "OFF" },
        { 55.0f,  "55"  },
        { 110.0f, "110" },
        { 200.0f, "200" },
        { 300.0f, "300" }
    }};

    g.setFont (juce::Font (juce::FontOptions (8.2f).withStyle ("Bold")));
    for (const auto& m : marks)
    {
        const float a = valueToAngle (m.hz);
        const float sn = std::sin (a), cs = -std::cos (a);
        const bool active = (std::abs (currentHz - m.hz) < 12.0f);

        g.setColour (active ? juce::Colour (0xff64c2f5) : juce::Colour (0xff5c6d82));
        g.fillEllipse (cx + sn * (outerR + 6.5f) - 1.5f, cy + cs * (outerR + 6.5f) - 1.5f, 3.0f, 3.0f);

        const float lx = std::clamp (cx + sn * (outerR + (compact ? 16.0f : 18.5f)), 13.0f, static_cast<float> (getWidth()) - 13.0f);
        const float ly = cy + cs * (outerR + (compact ? 15.0f : 16.5f));
        g.setColour (active ? juce::Colour (0xfff0f7ff) : juce::Colour (0xff9eb0c4));
        g.drawText (m.lbl, juce::Rectangle<float> (lx - 15.0f, ly - 6.0f, 30.0f, 12.0f), juce::Justification::centred);
    }

    g.setColour (juce::Colours::black.withAlpha (0.58f));
    g.fillEllipse (cx - outerR - 2.0f, cy - outerR + 1.5f, (outerR + 2.0f) * 2.0f, (outerR + 2.0f) * 2.0f);
    juce::ColourGradient bezel (juce::Colour (0xff3c4552), cx - outerR * 0.5f, cy - outerR * 0.5f,
                                juce::Colour (0xff12161d), cx + outerR * 0.6f, cy + outerR * 0.6f, true);
    g.setGradientFill (bezel);
    g.fillEllipse (cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);
    g.setColour (isHovered ? juce::Colour (0xff7fd4ff) : juce::Colour (0xff58677a));
    g.drawEllipse (cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f, isHovered ? 1.4f : 1.0f);

    const int capDiam = compact ? 44 : 50;
    const auto& capImg = assets->getOrCreateKnobCapCache (capDiam, LiveKnobStyle::EqInnerSteel);
    const float drawSz = static_cast<float> (capDiam) + 12.0f;
    g.drawImage (capImg, juce::Rectangle<float> (cx - drawSz * 0.5f, cy - drawSz * 0.5f, drawSz, drawSz),
                 juce::RectanglePlacement::stretchToFit);

    const float ang = valueToAngle (currentHz);
    juce::Path ptr;
    ptr.addRoundedRectangle (-1.5f, -outerR * 0.84f, 3.0f, outerR * 0.48f, 1.3f);
    ptr.applyTransform (juce::AffineTransform::rotation (ang).translated (cx, cy));
    g.setColour (juce::Colour (0xff0e131a));
    g.fillPath (ptr);

    juce::Path tip;
    tip.addRoundedRectangle (-0.75f, -outerR * 0.80f, 1.5f, outerR * 0.30f, 0.7f);
    tip.applyTransform (juce::AffineTransform::rotation (ang).translated (cx, cy));
    g.setColour (juce::Colour (0xfff2f8ff));
    g.fillPath (tip);

    g.setColour (juce::Colour (0xffd2deeb));
    g.setFont (juce::Font (juce::FontOptions (9.4f).withStyle ("Bold")));
    const juce::String txt = (currentHz <= 21.5f) ? "OFF (20 Hz)" : (juce::String (static_cast<int> (std::round (currentHz))) + " Hz");
    g.drawText (txt, readoutArea, juce::Justification::centred);
}

void LiveAnalogHpfKnob::mouseMove (const juce::MouseEvent&) { if (! isHovered) { isHovered = true; repaint(); } }
void LiveAnalogHpfKnob::mouseExit (const juce::MouseEvent&) { if (isHovered) { isHovered = false; repaint(); } }

void LiveAnalogHpfKnob::mouseDown (const juce::MouseEvent& e)
{
    if (! hpfAtt) return;
    isDragging = true;
    dragStartHz = currentHz;
    dragStartY = e.position.y;
    hpfAtt->beginGesture();
}

void LiveAnalogHpfKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! isDragging || ! hpfAtt) return;
    const float sens = e.mods.isShiftDown() ? 900.0f : 420.0f;
    const float deltaNorm = (dragStartY - e.position.y) / sens;
    const float nextHz = std::clamp (dragStartHz + deltaNorm * 280.0f, 20.0f, 300.0f);
    hpfAtt->setValueAsPartOfGesture (nextHz);
    if (onUserValueChanged) onUserValueChanged (nextHz);
}

void LiveAnalogHpfKnob::mouseUp (const juce::MouseEvent&)
{
    if (isDragging && hpfAtt) hpfAtt->endGesture();
    isDragging = false;
}

void LiveAnalogHpfKnob::mouseDoubleClick (const juce::MouseEvent&)
{
    if (hpfAtt)
    {
        hpfAtt->setValueAsCompleteGesture (20.0f);
        if (onUserValueChanged) onUserValueChanged (20.0f);
    }
}

void LiveAnalogHpfKnob::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (! hpfAtt || std::abs (wheel.deltaY) < 1e-4f) return;
    const float nextHz = std::clamp (currentHz + (wheel.deltaY > 0.0f ? 6.0f : -6.0f), 20.0f, 300.0f);
    hpfAtt->setValueAsCompleteGesture (nextHz);
    if (onUserValueChanged) onUserValueChanged (nextHz);
}

//==============================================================================
// LiveDualConcentricEqKnob (FOH Hardware Dual-Concentric: 5 Stepped Freqs + Gain)
//==============================================================================
LiveDualConcentricEqKnob::LiveDualConcentricEqKnob (juce::AudioProcessorValueTreeState& apvtsRef,
                                                    const juce::String& titleText,
                                                    const juce::String& unitText,
                                                    const juce::String& gainParamId,
                                                    const juce::String& freqParamId,
                                                    const juce::StringArray& freqLabelsList)
    : title (titleText), unitLabel (unitText), freqLabels (freqLabelsList)
{
    rebindParameters (apvtsRef, gainParamId, freqParamId);
}

void LiveDualConcentricEqKnob::rebindParameters (juce::AudioProcessorValueTreeState& apvtsRef,
                                                 const juce::String& gainParamId,
                                                 const juce::String& freqParamId)
{
    gainAtt.reset();
    freqAtt.reset();

    if (auto* gp = apvtsRef.getParameter (gainParamId))
    {
        gainAtt = std::make_unique<juce::ParameterAttachment> (*gp, [this] (float v)
        {
            gainDb = std::clamp (v, -12.0f, 12.0f);
            repaint();
        });
        gainAtt->sendInitialUpdate();
    }

    if (auto* fp = apvtsRef.getParameter (freqParamId))
    {
        freqAtt = std::make_unique<juce::ParameterAttachment> (*fp, [this] (float v)
        {
            const int maxIdx = std::max (0, freqLabels.size() - 1);
            freqIdx = std::clamp (static_cast<int> (std::round (v)), 0, maxIdx);
            repaint();
        });
        freqAtt->sendInitialUpdate();
    }
}

void LiveDualConcentricEqKnob::setFreqLabels (const juce::StringArray& newLabels)
{
    if (freqLabels == newLabels) return;
    freqLabels = newLabels;
    const int maxIdx = std::max (0, freqLabels.size() - 1);
    freqIdx = std::clamp (freqIdx, 0, maxIdx);
    repaint();
}

juce::Point<float> LiveDualConcentricEqKnob::getDialCentre() const noexcept
{
    auto b = getLocalBounds().toFloat();
    b.removeFromTop (14.0f);
    b.removeFromBottom (18.0f);
    return { b.getCentreX(), b.getCentreY() + 2.0f };
}

float LiveDualConcentricEqKnob::getOuterRadius() const noexcept { return getWidth() < 126 ? 30.0f : 34.0f; }
float LiveDualConcentricEqKnob::getInnerRadius() const noexcept { return getWidth() < 126 ? 19.0f : 21.5f; }

float LiveDualConcentricEqKnob::freqIndexToAngle (int idx) const noexcept
{
    const int n = std::max (1, freqLabels.size());
    if (n == 1) return 0.0f;
    const float span = 2.18f;
    const float frac = static_cast<float> (std::clamp (idx, 0, n - 1)) / static_cast<float> (n - 1);
    return -span + frac * (2.0f * span);
}

int LiveDualConcentricEqKnob::findClickedFreqLabel (juce::Point<float> pt) const noexcept
{
    const auto c = getDialCentre();
    const float outerR = getOuterRadius();
    for (int i = 0; i < freqLabels.size(); ++i)
    {
        const float a = freqIndexToAngle (i);
        const float lx = c.x + std::sin (a) * (outerR + 17.5f);
        const float ly = c.y - std::cos (a) * (outerR + 15.5f);
        if (juce::Rectangle<float> (lx - 18.0f, ly - 9.0f, 36.0f, 18.0f).contains (pt))
            return i;
    }
    return -1;
}

void LiveDualConcentricEqKnob::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff8fd4ff));
    g.setFont (juce::Font (juce::FontOptions (9.2f).withStyle ("Bold")));
    g.drawText (title, b.removeFromTop (14.0f), juce::Justification::centred);

    auto readoutArea = b.removeFromBottom (18.0f);
    const auto c = getDialCentre();
    const float outerR = getOuterRadius();
    const float innerR = getInnerRadius();

    g.setFont (juce::Font (juce::FontOptions (8.2f).withStyle ("Bold")));
    for (int i = 0; i < freqLabels.size(); ++i)
    {
        const float a = freqIndexToAngle (i);
        const float sn = std::sin (a), cs = -std::cos (a);
        const bool isSel = (i == freqIdx);

        g.setColour (isSel ? juce::Colour (0xff64c2f5) : juce::Colour (0xff58687c));
        const float dotR = isSel ? 2.1f : 1.4f;
        g.fillEllipse (c.x + sn * (outerR + 6.0f) - dotR, c.y + cs * (outerR + 6.0f) - dotR, dotR * 2.0f, dotR * 2.0f);

        const bool compact = (getWidth() < 126);
        const float lx = std::clamp (c.x + sn * (outerR + (compact ? 15.5f : 18.0f)), 14.0f, static_cast<float> (getWidth()) - 14.0f);
        const float ly = c.y + cs * (outerR + (compact ? 14.2f : 15.5f));
        g.setColour (isSel ? juce::Colour (0xfff2f8ff) : juce::Colour (0xff9eb0c4));
        g.drawText (freqLabels[i], juce::Rectangle<float> (lx - 16.0f, ly - 6.0f, 32.0f, 12.0f), juce::Justification::centred);
    }

    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (c.x - outerR + 1.0f, c.y - outerR + 3.0f, outerR * 2.0f, outerR * 2.0f);

    juce::ColourGradient outerGrad (juce::Colour (0xff414b57), c.x - outerR * 0.55f, c.y - outerR * 0.55f,
                                    juce::Colour (0xff12161c), c.x + outerR * 0.65f, c.y + outerR * 0.65f, true);
    g.setGradientFill (outerGrad);
    g.fillEllipse (c.x - outerR, c.y - outerR, outerR * 2.0f, outerR * 2.0f);

    constexpr int numNotches = 24;
    for (int k = 0; k < numNotches; ++k)
    {
        const float a = static_cast<float> (k) * (juce::MathConstants<float>::twoPi / static_cast<float> (numNotches));
        const float cs = std::cos (a), sn = std::sin (a);
        g.setColour ((std::cos (a + 2.35f) > 0.0f) ? juce::Colours::white.withAlpha (0.14f) : juce::Colours::black.withAlpha (0.36f));
        g.drawLine (c.x + cs * (innerR + 2.0f), c.y + sn * (innerR + 2.0f),
                    c.x + cs * (outerR - 1.5f), c.y + sn * (outerR - 1.5f), 1.4f);
    }

    const bool outerLit = (hoverTarget == DragTarget::OuterFreq || dragTarget == DragTarget::OuterFreq);
    g.setColour (outerLit ? juce::Colour (0xff7fd4ff) : juce::Colour (0xff5d6f84));
    g.drawEllipse (c.x - outerR, c.y - outerR, outerR * 2.0f, outerR * 2.0f, outerLit ? 1.5f : 1.0f);

    const float freqAngle = freqIndexToAngle (freqIdx);
    juce::Path fin;
    fin.addRoundedRectangle (-2.8f, -outerR - 3.2f, 5.6f, 11.5f, 2.0f);
    fin.applyTransform (juce::AffineTransform::rotation (freqAngle).translated (c.x, c.y));
    g.setColour (juce::Colour (0xff1c242e));
    g.fillPath (fin);
    g.setColour (juce::Colour (0xff64c2f5));
    g.strokePath (fin, juce::PathStrokeType (1.0f));

    juce::Path finLine;
    finLine.addRoundedRectangle (-0.75f, -outerR - 2.0f, 1.5f, 7.5f, 0.7f);
    finLine.applyTransform (juce::AffineTransform::rotation (freqAngle).translated (c.x, c.y));
    g.setColour (juce::Colour (0xfff0f8ff));
    g.fillPath (finLine);

    const int innerDiam = static_cast<int> (std::round (innerR * 2.0f));
    const auto& capImg = assets->getOrCreateKnobCapCache (innerDiam, LiveKnobStyle::EqInnerSteel);
    const float drawSz = static_cast<float> (innerDiam) + 12.0f;
    g.drawImage (capImg, juce::Rectangle<float> (c.x - drawSz * 0.5f, c.y - drawSz * 0.5f, drawSz, drawSz),
                 juce::RectanglePlacement::stretchToFit);

    const bool innerLit = (hoverTarget == DragTarget::InnerGain || dragTarget == DragTarget::InnerGain);
    if (innerLit)
    {
        g.setColour (juce::Colour (0xff8fd4ff).withAlpha (0.85f));
        g.drawEllipse (c.x - innerR, c.y - innerR, innerR * 2.0f, innerR * 2.0f, 1.3f);
    }

    constexpr float gainStart = -2.3561945f;
    constexpr float gainEnd   =  2.3561945f;
    const float gainNorm  = std::clamp ((gainDb + 12.0f) / 24.0f, 0.0f, 1.0f);
    const float gainAngle = gainStart + gainNorm * (gainEnd - gainStart);

    juce::Path gPtr;
    gPtr.addRoundedRectangle (-1.4f, -innerR * 0.86f, 2.8f, innerR * 0.52f, 1.1f);
    gPtr.applyTransform (juce::AffineTransform::rotation (gainAngle).translated (c.x, c.y));
    g.setColour (juce::Colour (0xff0e131a));
    g.fillPath (gPtr);

    juce::Path gTip;
    gTip.addRoundedRectangle (-0.7f, -innerR * 0.82f, 1.4f, innerR * 0.34f, 0.6f);
    gTip.applyTransform (juce::AffineTransform::rotation (gainAngle).translated (c.x, c.y));
    g.setColour (std::abs (gainDb) < 0.05f ? juce::Colour (0xfff2f8ff) : juce::Colour (0xff7fd4ff));
    g.fillPath (gTip);

    const juce::String signStr  = (gainDb > 0.04f ? "+" : "");
    const juce::String freqTxt  = (freqIdx >= 0 && freqIdx < freqLabels.size()) ? freqLabels[freqIdx] : "";
    const juce::String freqDisp = freqTxt.contains ("k") ? (freqTxt.replace ("k", " kHz")) : (freqTxt + " " + unitLabel);
    const juce::String readout  = signStr + juce::String (gainDb, 1) + " dB  |  " + freqDisp;
    g.setColour (juce::Colour (0xffd2deeb));
    g.setFont (juce::Font (juce::FontOptions (8.8f).withStyle ("Bold")));
    g.drawText (readout, readoutArea, juce::Justification::centred);
}

void LiveDualConcentricEqKnob::mouseMove (const juce::MouseEvent& e)
{
    const float d = e.position.getDistanceFrom (getDialCentre());
    DragTarget next = DragTarget::None;
    if (d <= getInnerRadius() + 1.5f)
        next = DragTarget::InnerGain;
    else if (d <= getOuterRadius() + 6.0f || findClickedFreqLabel (e.position) >= 0)
        next = DragTarget::OuterFreq;

    if (next != hoverTarget)
    {
        hoverTarget = next;
        setMouseCursor (hoverTarget != DragTarget::None ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void LiveDualConcentricEqKnob::mouseExit (const juce::MouseEvent&)
{
    hoverTarget = DragTarget::None;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void LiveDualConcentricEqKnob::mouseDown (const juce::MouseEvent& e)
{
    const int clickedLbl = findClickedFreqLabel (e.position);
    if (clickedLbl >= 0 && freqAtt)
    {
        freqAtt->setValueAsCompleteGesture (static_cast<float> (clickedLbl));
        if (onUserFreqChanged) onUserFreqChanged (clickedLbl);
        return;
    }

    const float d = e.position.getDistanceFrom (getDialCentre());
    dragStartX = e.position.x;
    dragStartY = e.position.y;

    if (d <= getInnerRadius() + 1.5f)
    {
        if (! gainAtt) return;
        dragTarget = DragTarget::InnerGain;
        dragStartGain = gainDb;
        gainAtt->beginGesture();
    }
    else if (d <= getOuterRadius() + 8.0f)
    {
        if (! freqAtt) return;
        dragTarget = DragTarget::OuterFreq;
        dragStartFreq = freqIdx;
        freqAtt->beginGesture();
    }
    repaint();
}

void LiveDualConcentricEqKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (dragTarget == DragTarget::InnerGain && gainAtt)
    {
        const float sens = e.mods.isShiftDown() ? 920.0f : 420.0f;
        const float deltaDb = ((dragStartY - e.position.y) / sens) * 24.0f;
        float nextDb = std::clamp (dragStartGain + deltaDb, -12.0f, 12.0f);
        if (std::abs (nextDb) < 0.14f) nextDb = 0.0f;
        gainAtt->setValueAsPartOfGesture (nextDb);
        if (onUserGainChanged) onUserGainChanged (nextDb);
    }
    else if (dragTarget == DragTarget::OuterFreq && freqAtt)
    {
        const float deltaPx = (e.position.x - dragStartX) + (dragStartY - e.position.y);
        const int step = static_cast<int> (std::round (deltaPx / 26.0f));
        const int maxIdx = std::max (0, freqLabels.size() - 1);
        const int nextIdx = std::clamp (dragStartFreq + step, 0, maxIdx);
        if (nextIdx != freqIdx)
        {
            freqAtt->setValueAsPartOfGesture (static_cast<float> (nextIdx));
            if (onUserFreqChanged) onUserFreqChanged (nextIdx);
        }
    }
}

void LiveDualConcentricEqKnob::mouseUp (const juce::MouseEvent&)
{
    if (dragTarget == DragTarget::InnerGain && gainAtt) gainAtt->endGesture();
    else if (dragTarget == DragTarget::OuterFreq && freqAtt) freqAtt->endGesture();
    dragTarget = DragTarget::None;
    repaint();
}

void LiveDualConcentricEqKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.position.getDistanceFrom (getDialCentre()) <= getInnerRadius() + 2.0f && gainAtt)
    {
        gainAtt->setValueAsCompleteGesture (0.0f);
        if (onUserGainChanged) onUserGainChanged (0.0f);
    }
}

void LiveDualConcentricEqKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (std::abs (wheel.deltaY) < 1e-4f) return;
    if (e.position.getDistanceFrom (getDialCentre()) <= getInnerRadius() + 1.5f && gainAtt)
    {
        const float nextDb = std::clamp (gainDb + (wheel.deltaY > 0.0f ? 0.4f : -0.4f), -12.0f, 12.0f);
        gainAtt->setValueAsCompleteGesture (nextDb);
        if (onUserGainChanged) onUserGainChanged (nextDb);
    }
    else if (freqAtt)
    {
        const int maxIdx = std::max (0, freqLabels.size() - 1);
        const int nextIdx = std::clamp (freqIdx + (wheel.deltaY > 0.0f ? 1 : -1), 0, maxIdx);
        freqAtt->setValueAsCompleteGesture (static_cast<float> (nextIdx));
        if (onUserFreqChanged) onUserFreqChanged (nextIdx);
    }
}

//==============================================================================
// MotionAnimatorPad (FOH Acoustic Trapezoid Radar — 100% Estetica Propia!)
// - Planta arquitectonica trapezoidal sincronizada 1:1 con el recinto 3D
// - Grilla en metros reales (Club 24m / Concert 34m / Stadium 65m)
// - Muestra las 4 capsulas numeradas 1..4 en tiempo real con estela propia
// - Limpieza instantanea de estela al cambiar figura/modo (0 lineas cruzadas!)
// - Dibujo libre CUSTOM DRAW directo dentro del trapezoide con des-proyeccion 1:1
//==============================================================================
MotionAnimatorPad::MotionAnimatorPad (ShangriLiveStudioProcessor& proc)
    : processor (proc)
{
    setOpaque (true);
    pMotionOn     = proc.apvts.getRawParameterValue ("motionOn");
    pMotionMode   = proc.apvts.getRawParameterValue ("motionMode");
    pMotionShape  = proc.apvts.getRawParameterValue ("motionShape");
    pMotionMirror = proc.apvts.getRawParameterValue ("motionMirror");
    pMotionDepthX = proc.apvts.getRawParameterValue ("motionDepthX");
    pMotionDepthY = proc.apvts.getRawParameterValue ("motionDepthY");
    pMotionStart  = proc.apvts.getRawParameterValue ("motionStart");
    pMotionRev    = proc.apvts.getRawParameterValue ("motionRev");
    pRoom         = proc.apvts.getRawParameterValue ("room");
    pMode         = proc.apvts.getRawParameterValue ("mode");

    for (size_t i = 0; i < 4; ++i)
    {
        const juce::String pfx = "mic" + juce::String (static_cast<int> (i) + 1);
        pMicX[i]      = proc.apvts.getRawParameterValue (pfx + "X");
        pMicY[i]      = proc.apvts.getRawParameterValue (pfx + "Y");
        pMicGain[i]   = proc.apvts.getRawParameterValue (pfx + "Gain");
        pMotionMic[i] = proc.apvts.getRawParameterValue ("motionMic" + juce::String (static_cast<int> (i) + 1));
    }
    startTimerHz (24);
}

void MotionAnimatorPad::clearAllTrails() noexcept
{
    trailHead.fill (0);
    trailCount.fill (0);
}

juce::Point<float> MotionAnimatorPad::stageRectToTrap (float sx, float sy, juce::Rectangle<float> inner) const noexcept
{
    const float topY     = inner.getY() + 10.0f;
    const float botY     = inner.getBottom() - 12.0f;
    const float topHalfW = inner.getWidth() * 0.27f;
    const float botHalfW = inner.getWidth() * 0.48f;
    const float cy       = juce::jmap (std::clamp (sy, 0.0f, 1.0f), 0.0f, 1.0f, topY, botY);
    const float halfW    = juce::jmap (std::clamp (sy, 0.0f, 1.0f), 0.0f, 1.0f, topHalfW, botHalfW);
    return { inner.getCentreX() + std::clamp (sx, -1.0f, 1.0f) * halfW, cy };
}

juce::Point<float> MotionAnimatorPad::trapToShapeNorm (juce::Point<float> pt) const noexcept
{
    const auto inner     = getLocalBounds().toFloat().reduced (8.0f, 5.0f);
    const float topY     = inner.getY() + 10.0f;
    const float botY     = inner.getBottom() - 12.0f;
    const float topHalfW = inner.getWidth() * 0.27f;
    const float botHalfW = inner.getWidth() * 0.48f;
    const float sy       = juce::jlimit (0.0f, 1.0f, (pt.y - topY) / std::max (1.0f, botY - topY));
    const float halfW    = juce::jmap (sy, 0.0f, 1.0f, topHalfW, botHalfW);
    const float sx       = juce::jlimit (-1.0f, 1.0f, (pt.x - inner.getCentreX()) / std::max (1.0f, halfW));
    return { sx, sy * 2.0f - 1.0f };
}

void MotionAnimatorPad::timerCallback()
{
    if (! isShowing())
        return;

    const int   shapeIdx  = pMotionShape  != nullptr ? std::clamp (static_cast<int> (pMotionShape->load (std::memory_order_relaxed)), 0, 12) : 5;
    const int   modeIdx   = pMotionMode   != nullptr ? std::clamp (static_cast<int> (pMotionMode->load (std::memory_order_relaxed)), 0, 1)   : 0;
    const int   mirrorIdx = pMotionMirror != nullptr ? std::clamp (static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)), 0, 2) : 1;
    const int   roomIdx   = pRoom         != nullptr ? std::clamp (static_cast<int> (pRoom->load (std::memory_order_relaxed)), 0, 2)         : 0;
    const int   plugMode  = pMode         != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1;
    const float dX        = pMotionDepthX != nullptr ? pMotionDepthX->load (std::memory_order_relaxed) : 0.65f;
    const float dY        = pMotionDepthY != nullptr ? pMotionDepthY->load (std::memory_order_relaxed) : 0.55f;
    const float startDeg  = pMotionStart  != nullptr ? pMotionStart->load  (std::memory_order_relaxed) : 0.0f;
    const bool  revOn     = pMotionRev    != nullptr && (pMotionRev->load (std::memory_order_relaxed) >= 0.5f);
    const bool  active    = processor.isMotionAnimatorActive();
    const bool  playing   = processor.isHostPlaying();
    const float phNow     = processor.getMotionPhase();

    std::uint8_t micMask = 0;
    bool micsChanged = false;
    std::array<float, 4> curMicX {}, curMicY {}, curMicG {};

    for (size_t i = 0; i < 4; ++i)
    {
        if (pMotionMic[i] != nullptr && pMotionMic[i]->load (std::memory_order_relaxed) >= 0.5f)
            micMask |= static_cast<std::uint8_t> (1u << i);

        curMicX[i] = pMicX[i]    != nullptr ? pMicX[i]->load    (std::memory_order_relaxed) : 0.0f;
        curMicY[i] = pMicY[i]    != nullptr ? pMicY[i]->load    (std::memory_order_relaxed) : 0.5f;
        curMicG[i] = pMicGain[i] != nullptr ? pMicGain[i]->load (std::memory_order_relaxed) : 0.0f;

        if (std::abs (curMicX[i] - lastMicX[i]) > 0.0005f
            || std::abs (curMicY[i] - lastMicY[i]) > 0.0005f
            || std::abs (curMicG[i] - lastMicGain[i]) > 0.002f)
        {
            micsChanged = true;
        }
    }

    setMouseCursor (shapeIdx == 12 ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);

    const bool startChanged  = std::abs (startDeg - lastStartDeg) > 0.1f;
    const bool configChanged = (shapeIdx != lastShape) || (modeIdx != lastMode)
                            || (mirrorIdx != lastMirror) || (micMask != lastMicMask)
                            || (active != lastActive) || (revOn != lastRev) || startChanged;

    const bool playingChanged = (playing != lastPlaying);
    if (configChanged || ! playing)
        clearAllTrails();

    bool animPosChanged = false;
    std::array<float, 4> curAnimX {}, curAnimY {};
    for (int s = 0; s < 4; ++s)
    {
        const auto u = static_cast<size_t> (s);
        float mx = curMicX[u], my = curMicY[u];
        if (active)
            processor.getAnimatedMicPos (s, mx, my);
        curAnimX[u] = mx;
        curAnimY[u] = my;
        if (std::abs (mx - lastAnimX[u]) > 0.0005f || std::abs (my - lastAnimY[u]) > 0.0005f)
            animPosChanged = true;

        if (active && playing && (((micMask >> s) & 0x01u) != 0))
        {
            trailHead[u] = (trailHead[u] + 1) % TrailLen;
            trails[u][static_cast<size_t> (trailHead[u])] = { mx, my };
            trailCount[u] = std::min (TrailLen, trailCount[u] + 1);
        }
        else
        {
            trailCount[u] = 0;
        }
    }

    const bool baseChanged = configChanged || micsChanged || (roomIdx != lastRoom) || (plugMode != lastPlugMode)
                          || std::abs (dX - lastDepthX) > 0.002f || std::abs (dY - lastDepthY) > 0.002f;
    if (baseChanged)
        radarCacheDirty = true;

    const bool changed = baseChanged || playingChanged || animPosChanged
                      || (active && playing && std::abs (phNow - lastPhase) > 0.001f);

    if (changed)
    {
        lastShape    = shapeIdx;
        lastMode     = modeIdx;
        lastMirror   = mirrorIdx;
        lastRoom     = roomIdx;
        lastPlugMode = plugMode;
        lastMicMask  = micMask;
        lastActive   = active;
        lastPlaying  = playing;
        lastRev      = revOn;
        lastPhase    = phNow;
        lastDepthX   = dX;
        lastDepthY   = dY;
        lastStartDeg = startDeg;
        lastMicX     = curMicX;
        lastMicY     = curMicY;
        lastMicGain  = curMicG;
        lastAnimX    = curAnimX;
        lastAnimY    = curAnimY;
        repaint();
    }
}

void MotionAnimatorPad::mouseDown (const juce::MouseEvent& e)
{
    const int shapeIdx = pMotionShape != nullptr ? static_cast<int> (pMotionShape->load (std::memory_order_relaxed)) : 5;
    if (shapeIdx != 12)
    {
        if (auto* p = processor.apvts.getParameter ("motionShape"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (12.0f));
            p->endChangeGesture();
        }
    }

    clearAllTrails();
    isDrawing = true;
    rawDrawPts.clear();

    const auto pt = trapToShapeNorm (e.position);
    rawDrawPts.push_back (pt);
    smoothDrawPos = pt;
    hasSmoothPos = true;
    usedStraightLines = e.mods.isShiftDown();
    shiftStraightActive = e.mods.isShiftDown();
    straightAnchor = pt;
    straightPreview = pt;
    repaint();
}

void MotionAnimatorPad::mouseDrag (const juce::MouseEvent& e)
{
    if (! isDrawing) return;

    const auto rawPt = trapToShapeNorm (e.position);
    const bool shiftDown = e.mods.isShiftDown();

    if (shiftDown)
    {
        if (! shiftStraightActive)
        {
            shiftStraightActive = true;
            usedStraightLines = true;
            straightAnchor = rawDrawPts.empty() ? rawPt : rawDrawPts.back();
        }
        straightPreview = rawPt;
        repaint();
        return;
    }

    if (shiftStraightActive)
    {
        if (rawDrawPts.empty() || rawDrawPts.back().getDistanceFrom (straightPreview) > 0.02f)
            rawDrawPts.push_back (straightPreview);
        smoothDrawPos = straightPreview;
        shiftStraightActive = false;
    }

    if (! hasSmoothPos)
    {
        smoothDrawPos = rawPt;
        hasSmoothPos = true;
    }

    const float pullDist = smoothDrawPos.getDistanceFrom (rawPt);
    if (pullDist > 0.042f)
    {
        smoothDrawPos = smoothDrawPos + (rawPt - smoothDrawPos) * 0.48f;
        if (rawDrawPts.empty() || rawDrawPts.back().getDistanceFrom (smoothDrawPos) > 0.045f)
        {
            rawDrawPts.push_back (smoothDrawPos);
            repaint();
        }
    }
}

void MotionAnimatorPad::mouseUp (const juce::MouseEvent&)
{
    if (! isDrawing) return;
    if (shiftStraightActive)
    {
        if (rawDrawPts.empty() || rawDrawPts.back().getDistanceFrom (straightPreview) > 0.02f)
            rawDrawPts.push_back (straightPreview);
        shiftStraightActive = false;
    }
    isDrawing = false;
    hasSmoothPos = false;
    commitDrawnCurve();
    clearAllTrails();
    repaint();
}

void MotionAnimatorPad::commitDrawnCurve()
{
    if (rawDrawPts.size() < 2) return;

    std::vector<juce::Point<float>> closed = rawDrawPts;
    if (closed.front().getDistanceFrom (closed.back()) > 0.08f)
        closed.push_back (closed.front());

    std::vector<float> cumLen (closed.size(), 0.0f);
    for (size_t i = 1; i < closed.size(); ++i)
        cumLen[i] = cumLen[i - 1] + closed[i - 1].getDistanceFrom (closed[i]);

    const float totalLen = cumLen.back();
    if (totalLen < 1e-4f) return;

    std::array<float, MotionCurveEval::CustomPoints> xs {}, ys {};
    size_t seg = 0;
    for (int k = 0; k < MotionCurveEval::CustomPoints; ++k)
    {
        const float target = (static_cast<float> (k) / static_cast<float> (MotionCurveEval::CustomPoints)) * totalLen;
        while (seg + 1 < cumLen.size() - 1 && cumLen[seg + 1] < target)
            ++seg;
        const float segLen = std::max (1e-6f, cumLen[seg + 1] - cumLen[seg]);
        const float f = std::clamp ((target - cumLen[seg]) / segLen, 0.0f, 1.0f);
        xs[static_cast<size_t> (k)] = closed[seg].x + (closed[seg + 1].x - closed[seg].x) * f;
        ys[static_cast<size_t> (k)] = closed[seg].y + (closed[seg + 1].y - closed[seg].y) * f;
    }

    const int numPasses = usedStraightLines ? 1 : 5;
    for (int pass = 0; pass < numPasses; ++pass)
    {
        auto sx = xs;
        auto sy = ys;
        for (int k = 0; k < MotionCurveEval::CustomPoints; ++k)
        {
            const auto prev = static_cast<size_t> ((k + MotionCurveEval::CustomPoints - 1) % MotionCurveEval::CustomPoints);
            const auto cur  = static_cast<size_t> (k);
            const auto next = static_cast<size_t> ((k + 1) % MotionCurveEval::CustomPoints);
            xs[cur] = 0.25f * sx[prev] + 0.50f * sx[cur] + 0.25f * sx[next];
            ys[cur] = 0.25f * sy[prev] + 0.50f * sy[cur] + 0.25f * sy[next];
        }
    }

    processor.setCustomMotionCurve (xs, ys);
    radarCacheDirty = true;
}

void MotionAnimatorPad::rebuildRadarStaticCache (int w, int h, bool skipOrbits)
{
    const int cw = std::max (1, w);
    const int ch = std::max (1, h);
    constexpr int retinaScale = 2;

    if (! radarStaticCache.isValid() || radarCacheW != cw || radarCacheH != ch)
        radarStaticCache = juce::Image (juce::Image::RGB, cw * retinaScale, ch * retinaScale, false);
    juce::Graphics g (radarStaticCache);
    g.addTransform (juce::AffineTransform::scale (static_cast<float> (retinaScale)));

    const auto area  = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (cw), static_cast<float> (ch));
    const auto inner = area.reduced (8.0f, 5.0f);

    g.fillAll (juce::Colour (0xff0a0f16));
    juce::ColourGradient glassBg (juce::Colour (0xff101924), area.getCentreX(), area.getY(),
                                  juce::Colour (0xff080c12), area.getCentreX(), area.getBottom(), false);
    g.setGradientFill (glassBg);
    g.fillRoundedRectangle (area.reduced (1.0f), 5.0f);

    const bool mOn       = (pMotionOn   != nullptr) && (pMotionOn->load (std::memory_order_relaxed) >= 0.5f);
    const int  mModeIdx  = pMotionMode  != nullptr ? std::clamp (static_cast<int> (pMotionMode->load (std::memory_order_relaxed)), 0, 1) : 0;
    const int  shapeIdx  = pMotionShape != nullptr ? std::clamp (static_cast<int> (pMotionShape->load (std::memory_order_relaxed)), 0, 12) : 5;
    const int  roomIdx   = pRoom        != nullptr ? std::clamp (static_cast<int> (pRoom->load (std::memory_order_relaxed)), 0, 2) : 0;
    const int  plugMode  = pMode        != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1;
    const bool revOn     = (pMotionRev  != nullptr) && (pMotionRev->load (std::memory_order_relaxed) >= 0.5f);

    const auto pTL = stageRectToTrap (-1.0f, 0.0f, inner);
    const auto pTR = stageRectToTrap ( 1.0f, 0.0f, inner);
    const auto pBR = stageRectToTrap ( 1.0f, 1.0f, inner);
    const auto pBL = stageRectToTrap (-1.0f, 1.0f, inner);

    juce::Path trap;
    trap.startNewSubPath (pTL);
    trap.lineTo (pTR);
    trap.lineTo (pBR);
    trap.lineTo (pBL);
    trap.closeSubPath();

    g.setColour (juce::Colour (0xff101d29).withAlpha (0.88f));
    g.fillPath (trap);

    g.setColour (juce::Colour (0xff3a5870).withAlpha (0.34f));
    for (float nx : { -0.5f, 0.0f, 0.5f })
        g.drawLine (juce::Line<float> (stageRectToTrap (nx, 0.0f, inner), stageRectToTrap (nx, 1.0f, inner)), nx == 0.0f ? 0.9f : 0.7f);

    const float maxDistM = (roomIdx == 0) ? 18.0f : ((roomIdx == 1) ? 25.0f : 48.0f);
    g.setFont (juce::Font (juce::FontOptions (7.3f).withStyle ("Bold")));
    for (int k = 1; k <= 3; ++k)
    {
        const float ny = static_cast<float> (k) * 0.25f;
        const auto a = stageRectToTrap (-1.0f, ny, inner);
        const auto b = stageRectToTrap ( 1.0f, ny, inner);
        g.setColour (juce::Colour (0xff3a5870).withAlpha (0.34f));
        g.drawLine (a.x, a.y, b.x, b.y, 0.75f);

        const int meters = static_cast<int> (std::round (ny * maxDistM));
        g.setColour (juce::Colour (0xff6b8da8).withAlpha (0.78f));
        g.drawText (juce::String (meters) + "m",
                    juce::Rectangle<float> (b.x - 24.0f, b.y - 9.5f, 22.0f, 9.0f),
                    juce::Justification::centredRight);
    }

    g.setColour (juce::Colour (0xff4a6c87).withAlpha (0.72f));
    g.strokePath (trap, juce::PathStrokeType (1.05f));
    g.setColour (juce::Colour (0xff4ee0b8).withAlpha (0.85f));
    g.drawLine (pTL.x, pTL.y, pTR.x, pTR.y, 2.0f);

    g.setFont (juce::Font (juce::FontOptions (7.5f).withStyle ("Bold")));
    g.setColour (juce::Colour (0xff7fc8ee).withAlpha (0.88f));
    g.drawText ("STAGE", juce::Rectangle<float> (inner.getCentreX() - 28.0f, inner.getY() - 1.0f, 56.0f, 10.0f), juce::Justification::centred);
    g.setColour (juce::Colour (0xff617e96));
    g.drawText ("L", juce::Rectangle<float> (pBL.x + 1.0f, pBL.y + 1.0f, 12.0f, 10.0f), juce::Justification::centredLeft);
    g.drawText ("R", juce::Rectangle<float> (pBR.x - 13.0f, pBR.y + 1.0f, 12.0f, 10.0f), juce::Justification::centredRight);

    auto drawArrowHead = [&g] (juce::Point<float> tip, juce::Point<float> dirUnit, float sz, juce::Colour col)
    {
        const juce::Point<float> perp (-dirUnit.y, dirUnit.x);
        juce::Path ah;
        ah.startNewSubPath (tip - dirUnit * sz + perp * (sz * 0.56f));
        ah.lineTo          (tip);
        ah.lineTo          (tip - dirUnit * sz - perp * (sz * 0.56f));
        g.setColour (col);
        g.strokePath (ah, juce::PathStrokeType (1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    };

    if (! skipOrbits)
    {
        const bool is1D = ShangriLiveStudioProcessor::isDepthOnlyShape (shapeIdx)
                       || ShangriLiveStudioProcessor::isPanOnlyShape   (shapeIdx);
        const bool singleStageOrbit = (mModeIdx == 1 && ! is1D);
        bool drewStageOrbit = false;

        for (int s = 0; s < 4; ++s)
        {
            const auto u = static_cast<size_t> (s);
            if (plugMode == 0 && s == 0) continue;
            const bool isMicAnim = (pMotionMic[u] != nullptr) && (pMotionMic[u]->load (std::memory_order_relaxed) >= 0.5f);
            if (! isMicAnim) continue;
            if (singleStageOrbit && drewStageOrbit) break;

            juce::Path orbit;
            constexpr int N = 96;
            for (int k = 0; k <= N; ++k)
            {
                const float ph = static_cast<float> (k) / static_cast<float> (N);
                float tx = 0.0f, ty = 0.5f;
                processor.computeMotionTargetForStand (s, ph, tx, ty);
                const auto pt = stageRectToTrap (tx, ty, inner);
                if (k == 0) orbit.startNewSubPath (pt);
                else        orbit.lineTo (pt);
            }

            const float alphaGlow = singleStageOrbit ? (mOn ? 0.24f : 0.13f) : (mOn ? 0.14f : 0.08f);
            const float alphaLine = singleStageOrbit ? (mOn ? 0.84f : 0.50f) : (mOn ? 0.52f : 0.30f);
            const juce::Colour lineCol = mOn ? juce::Colour (0xff4ee0b8) : juce::Colour (0xff5cb8ed);

            g.setColour (lineCol.withAlpha (alphaGlow));
            g.strokePath (orbit, juce::PathStrokeType (3.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (lineCol.withAlpha (alphaLine));
            g.strokePath (orbit, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float dirStep = revOn ? -0.016f : 0.016f;
            const std::array<float, 2> arrowPhases { 0.23f, 0.73f };
            for (float aPh : arrowPhases)
            {
                float x0 = 0.0f, y0 = 0.5f, x1 = 0.0f, y1 = 0.5f;
                processor.computeMotionTargetForStand (s, aPh, x0, y0);
                processor.computeMotionTargetForStand (s, aPh + dirStep, x1, y1);
                const auto p0 = stageRectToTrap (x0, y0, inner);
                const auto p1 = stageRectToTrap (x1, y1, inner);
                const auto dv = p1 - p0;
                const float len = std::hypot (dv.x, dv.y);
                if (len > 1.2f)
                    drawArrowHead (p1, { dv.x / len, dv.y / len }, singleStageOrbit ? 5.2f : 4.2f,
                                   lineCol.withAlpha (singleStageOrbit ? (mOn ? 0.96f : 0.68f) : (mOn ? 0.70f : 0.45f)));
            }

            if (singleStageOrbit) drewStageOrbit = true;
        }

        for (int s = 0; s < 4; ++s)
        {
            const auto u = static_cast<size_t> (s);
            if (plugMode == 0 && s == 0) continue;
            const bool isMicAnim = (pMotionMic[u] != nullptr) && (pMotionMic[u]->load (std::memory_order_relaxed) >= 0.5f);
            if (! isMicAnim) continue;

            float sx = 0.0f, sy = 0.5f;
            processor.computeMotionTargetForStand (s, 0.0f, sx, sy);
            const auto stPt = stageRectToTrap (sx, sy, inner);
            constexpr float dR = 3.8f;
            juce::Path diamond;
            diamond.startNewSubPath (stPt.x,      stPt.y - dR);
            diamond.lineTo          (stPt.x + dR, stPt.y);
            diamond.lineTo          (stPt.x,      stPt.y + dR);
            diamond.lineTo          (stPt.x - dR, stPt.y);
            diamond.closeSubPath();

            g.setColour (juce::Colour (0xff091217));
            g.fillPath (diamond);
            g.setColour (juce::Colour (0xff78f5d2).withAlpha (mOn ? 0.95f : 0.75f));
            g.strokePath (diamond, juce::PathStrokeType (1.15f));
        }
    }

    static constexpr std::array<const char*, 13> shapeFooterNames {
        "F-B LINEAR  (MICROSHIFT / DOPPLER)",
        "F-B SMOOTH  (BREATH / COMB PHASER)",
        "L-R PAN  (CONSTANT DISTANCE)",
        "DIAGONAL  (CROSS-STAGE / MIR-X)",
        "SWELL RAMP  (85% SLOW / 15% SOFT)",
        "STAGE ARCH  (DRY CTR / DEEP SIDES)",
        "HALL PENDULUM  (WIDE SIDES / DIP CTR)",
        "CIRCLE 360  (ORBIT / FLY-BY)",
        "SQUARE  (4-CORNER PERIMETER)",
        "V-BLOOM  (MONO FOCUS -> WIDE HALL)",
        "INFINITY  (FIGURE-8 WEAVE)",
        "ORGANIC DRIFT  (HUMAN HAAS)",
        "DRAG: SMOOTH  |  SHIFT: STRAIGHT"
    };
    g.setColour (mOn ? juce::Colour (0xff6eecc8).withAlpha (0.88f) : juce::Colour (0xff7a96b0).withAlpha (0.82f));
    g.setFont (juce::Font (juce::FontOptions (7.2f).withStyle ("Bold")));
    g.drawText (shapeFooterNames[static_cast<size_t> (shapeIdx)],
                juce::Rectangle<float> (pBL.x + 14.0f, pBL.y + 1.0f, (pBR.x - pBL.x) - 28.0f, 10.5f),
                juce::Justification::centred);

    g.setColour (mOn ? juce::Colour (0xff4ee0b8).withAlpha (0.78f) : juce::Colour (0xff3b4d61));
    g.drawRoundedRectangle (area.reduced (1.0f), 5.0f, 1.1f);

    radarCacheW = cw;
    radarCacheH = ch;
    radarCacheSkipOrbits = skipOrbits;
    radarCacheDirty = false;
}

void MotionAnimatorPad::paint (juce::Graphics& g)
{
    const int w = getWidth();
    const int h = getHeight();
    if (w <= 0 || h <= 0) return;

    if (radarCacheDirty || ! radarStaticCache.isValid() || radarCacheW != w || radarCacheH != h || radarCacheSkipOrbits != isDrawing)
        rebuildRadarStaticCache (w, h, isDrawing);

    const auto area  = getLocalBounds().toFloat();
    const auto inner = area.reduced (8.0f, 5.0f);
    g.drawImage (radarStaticCache, area, juce::RectanglePlacement::stretchToFit);

    if (isDrawing)
    {
        if (rawDrawPts.size() >= 2)
        {
            juce::Path drawPath;
            for (size_t i = 0; i < rawDrawPts.size(); ++i)
            {
                const auto pt = stageRectToTrap (rawDrawPts[i].x, (rawDrawPts[i].y + 1.0f) * 0.5f, inner);
                if (i == 0) drawPath.startNewSubPath (pt);
                else        drawPath.lineTo (pt);
            }
            g.setColour (juce::Colour (0xff4ee0b8));
            g.strokePath (drawPath, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        if (shiftStraightActive)
        {
            const auto pA = stageRectToTrap (straightAnchor.x,  (straightAnchor.y  + 1.0f) * 0.5f, inner);
            const auto pB = stageRectToTrap (straightPreview.x, (straightPreview.y + 1.0f) * 0.5f, inner);
            float dash[2] = { 4.0f, 3.0f };
            g.setColour (juce::Colour (0xff9ef7df));
            g.drawDashedLine (juce::Line<float> (pA, pB), dash, 2, 1.5f);
            g.fillEllipse (pA.x - 3.0f, pA.y - 3.0f, 6.0f, 6.0f);
            g.fillEllipse (pB.x - 3.0f, pB.y - 3.0f, 6.0f, 6.0f);
        }
        return;
    }

    const bool mOn      = (pMotionOn != nullptr) && (pMotionOn->load (std::memory_order_relaxed) >= 0.5f);
    const int  plugMode = pMode      != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1;

    static const std::array<juce::Colour, 4> standCols {
        juce::Colour (0xff64c2f5), // 1: CLOSE (Cyan)
        juce::Colour (0xfff2b45a), // 2: FOH   (Warm Gold)
        juce::Colour (0xff4ee0b8), // 3: SHOT L (Mint)
        juce::Colour (0xffe8f0f8)  // 4: SHOT R (Ice White)
    };

    for (int s = 0; s < 4; ++s)
    {
        const auto u = static_cast<size_t> (s);
        if (plugMode == 0 && s == 0) continue;
        const float gain = (pMicGain[u] != nullptr) ? pMicGain[u]->load (std::memory_order_relaxed) : 0.0f;
        const bool isMicAnim = mOn && (pMotionMic[u] != nullptr) && (pMotionMic[u]->load (std::memory_order_relaxed) >= 0.5f);
        if (gain <= 0.005f && ! isMicAnim) continue;

        const auto col = standCols[u];

        if (isMicAnim && trailCount[u] > 1)
        {
            for (int k = 1; k < trailCount[u]; ++k)
            {
                const int iPrev = (trailHead[u] - k + TrailLen) % TrailLen;
                const int iCur  = (trailHead[u] - k + 1 + TrailLen) % TrailLen;
                const auto pA = stageRectToTrap (trails[u][static_cast<size_t> (iPrev)].x, trails[u][static_cast<size_t> (iPrev)].y, inner);
                const auto pB = stageRectToTrap (trails[u][static_cast<size_t> (iCur)].x,  trails[u][static_cast<size_t> (iCur)].y,  inner);
                const float fade = 1.0f - (static_cast<float> (k) / static_cast<float> (trailCount[u]));
                g.setColour (col.withAlpha (fade * 0.72f));
                g.drawLine (pA.x, pA.y, pB.x, pB.y, 0.9f + fade * 1.8f);
            }
        }

        float mx = 0.0f, my = 0.5f;
        if (mOn)
            processor.getAnimatedMicPos (s, mx, my);
        else
        {
            mx = pMicX[u] != nullptr ? pMicX[u]->load (std::memory_order_relaxed) : 0.0f;
            my = pMicY[u] != nullptr ? pMicY[u]->load (std::memory_order_relaxed) : 0.5f;
        }

        const auto pt = stageRectToTrap (mx, my, inner);
        const float r = isMicAnim ? 6.2f : 5.0f;

        if (isMicAnim)
        {
            g.setColour (col.withAlpha (0.28f));
            g.fillEllipse (pt.x - r * 1.6f, pt.y - r * 1.6f, r * 3.2f, r * 3.2f);
        }

        g.setColour (juce::Colour (0xff0b1118).withAlpha (isMicAnim ? 0.96f : 0.84f));
        g.fillEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
        g.setColour (col.withAlpha (isMicAnim ? 1.0f : 0.72f));
        g.drawEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f, isMicAnim ? 1.4f : 1.0f);

        g.setColour (isMicAnim ? juce::Colour (0xfff4fcff) : col.withAlpha (0.88f));
        g.setFont (juce::Font (juce::FontOptions (isMicAnim ? 8.2f : 7.4f).withStyle ("Bold")));
        g.drawText (juce::String (s + 1), juce::Rectangle<float> (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f), juce::Justification::centred);
    }
}

//==============================================================================
// MotionShapeSelector (12 Trayectorias Acusticas con Flechas + CUSTOM DRAW)
//==============================================================================
MotionShapeSelector::MotionShapeSelector (juce::AudioProcessorValueTreeState& apvtsRef)
{
    if (auto* p = apvtsRef.getParameter ("motionShape"))
    {
        shapeAtt = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            selectedShape = std::clamp (static_cast<int> (std::round (v)), 0, 12);
            repaint();
        });
        shapeAtt->sendInitialUpdate();
    }
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

juce::Rectangle<float> MotionShapeSelector::getCellRect (int idx) const noexcept
{
    const float w = static_cast<float> (getWidth());
    const float h = static_cast<float> (getHeight());
    constexpr float gap = 4.0f;
    const float cellW = (w - gap * 4.0f) / 5.0f;
    const float cellH = (h - gap * 2.0f) / 3.0f;

    if (idx < 10)
    {
        const int row = idx / 5;
        const int col = idx % 5;
        return { col * (cellW + gap), row * (cellH + gap), cellW, cellH };
    }
    if (idx == 10 || idx == 11)
    {
        const int col = idx - 10;
        return { col * (cellW + gap), 2.0f * (cellH + gap), cellW, cellH };
    }
    return { 2.0f * (cellW + gap), 2.0f * (cellH + gap), cellW * 3.0f + gap * 2.0f, cellH };
}

int MotionShapeSelector::hitTestCell (juce::Point<float> pt) const noexcept
{
    for (int i = 0; i < 13; ++i)
        if (getCellRect (i).contains (pt))
            return i;
    return -1;
}

void MotionShapeSelector::paint (juce::Graphics& g)
{
    static constexpr std::array<const char*, 12> cellLabels {
        "F-B LIN", "F-B SIN", "L-R PAN", "DIAGONAL", "SWELL",
        "ARCH",    "PENDUL",  "CIRCLE",  "SQUARE",   "V-BLOOM",
        "INFIN",   "DRIFT"
    };

    auto drawMiniArrow = [&g] (juce::Point<float> tip, juce::Point<float> dirUnit, float sz, juce::Colour col)
    {
        const juce::Point<float> perp (-dirUnit.y, dirUnit.x);
        juce::Path ah;
        ah.startNewSubPath (tip - dirUnit * sz + perp * (sz * 0.62f));
        ah.lineTo          (tip);
        ah.lineTo          (tip - dirUnit * sz - perp * (sz * 0.62f));
        g.setColour (col);
        g.strokePath (ah, juce::PathStrokeType (1.15f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    };

    for (int i = 0; i < 13; ++i)
    {
        const auto r = getCellRect (i);
        const bool sel = (i == selectedShape);
        const bool hov = (i == hoveredShape);

        g.setColour (sel ? juce::Colour (0xff16292d) : (hov ? juce::Colour (0xff1d2733) : juce::Colour (0xff121820)));
        g.fillRoundedRectangle (r, 3.5f);
        g.setColour (sel ? juce::Colour (0xff4ee0b8) : (hov ? juce::Colour (0xff566b82) : juce::Colour (0xff313f50)));
        g.drawRoundedRectangle (r, 3.5f, sel ? 1.25f : 0.85f);

        // Micro-LED horizontal superior estilo consola FOH
        const float ledW = (i == 12) ? (r.getWidth() * 0.40f) : (r.getWidth() * 0.48f);
        const juce::Rectangle<float> ledBar (r.getCentreX() - ledW * 0.5f, r.getY() + 2.0f, ledW, 1.8f);
        if (sel)
        {
            g.setColour (juce::Colour (0xff4ee0b8).withAlpha (0.36f));
            g.fillRoundedRectangle (ledBar.expanded (2.0f, 0.9f), 1.4f);
            g.setColour (juce::Colour (0xff78f5d2));
        }
        else
        {
            g.setColour (juce::Colour (0xff263240));
        }
        g.fillRoundedRectangle (ledBar, 1.0f);

        if (i < 12)
        {
            const auto iconR = juce::Rectangle<float> (r.getX() + 7.5f, r.getY() + 5.5f, r.getWidth() - 15.0f, r.getHeight() - 15.0f);
            const float cx = iconR.getCentreX();
            const float cy = iconR.getCentreY();
            const float hw = iconR.getWidth()  * 0.46f;
            const float hh = iconR.getHeight() * 0.46f;
            const juce::Colour fgCol = sel ? juce::Colour (0xffe8fff8) : juce::Colour (0xffa8c0d8);
            const float stW = sel ? 1.38f : 1.08f;

            juce::Path p;
            if (i == 0) // 01 F-B LINEAR (triangular V/chevron con doble punta de flecha!)
            {
                p.startNewSubPath (cx - hw * 0.55f, cy + hh);
                p.lineTo          (cx,              cy - hh);
                p.lineTo          (cx + hw * 0.55f, cy + hh);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx - hw * 0.55f, cy + hh }, { -0.40f, 0.92f }, 3.2f, fgCol);
                drawMiniArrow ({ cx + hw * 0.55f, cy + hh }, {  0.40f, 0.92f }, 3.2f, fgCol);
            }
            else if (i == 1) // 02 F-B SMOOTH (onda senoidal suave con flecha)
            {
                constexpr int N = 32;
                for (int k = 0; k <= N; ++k)
                {
                    const float u = static_cast<float> (k) / static_cast<float> (N);
                    const float px = cx - hw + u * (hw * 2.0f);
                    const float py = cy - std::sin (u * juce::MathConstants<float>::twoPi * 1.25f) * hh;
                    if (k == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
                }
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx + hw, cy - hh }, { 0.80f, -0.60f }, 3.0f, fgCol);
            }
            else if (i == 2) // 03 L-R PAN (linea horizontal con doble flecha L <-> R)
            {
                p.startNewSubPath (cx - hw, cy);
                p.lineTo          (cx + hw, cy);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx - hw, cy }, { -1.0f, 0.0f }, 3.1f, fgCol);
                drawMiniArrow ({ cx + hw, cy }, {  1.0f, 0.0f }, 3.1f, fgCol);
            }
            else if (i == 3) // 04 DIAGONAL (flecha doble cruzada)
            {
                p.startNewSubPath (cx - hw * 0.85f, cy - hh * 0.90f);
                p.lineTo          (cx + hw * 0.85f, cy + hh * 0.90f);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx - hw * 0.85f, cy - hh * 0.90f }, { -0.78f, -0.62f }, 3.1f, fgCol);
                drawMiniArrow ({ cx + hw * 0.85f, cy + hh * 0.90f }, {  0.78f,  0.62f }, 3.1f, fgCol);
            }
            else if (i == 4) // 05 SWELL RAMP (rampa asimetrica 85% / 15% con flecha)
            {
                p.startNewSubPath (cx - hw, cy + hh * 0.85f);
                p.quadraticTo     (cx + hw * 0.10f, cy + hh * 0.55f, cx + hw * 0.72f, cy - hh * 0.90f);
                p.lineTo          (cx + hw, cy + hh * 0.85f);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx + hw * 0.72f, cy - hh * 0.90f }, { 0.62f, -0.78f }, 3.0f, fgCol);
            }
            else if (i == 5) // 06 STAGE ARCH (arco hacia arriba con doble flecha)
            {
                p.startNewSubPath (cx - hw * 0.92f, cy + hh * 0.90f);
                p.quadraticTo     (cx, cy - hh * 2.10f, cx + hw * 0.92f, cy + hh * 0.90f);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx - hw * 0.92f, cy + hh * 0.90f }, { -0.35f, 0.93f }, 3.0f, fgCol);
                drawMiniArrow ({ cx + hw * 0.92f, cy + hh * 0.90f }, {  0.35f, 0.93f }, 3.0f, fgCol);
            }
            else if (i == 6) // 07 HALL PENDULUM (arco U hacia abajo con doble flecha)
            {
                p.startNewSubPath (cx - hw * 0.92f, cy - hh * 0.85f);
                p.quadraticTo     (cx, cy + hh * 2.10f, cx + hw * 0.92f, cy - hh * 0.85f);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx - hw * 0.92f, cy - hh * 0.85f }, { -0.35f, -0.93f }, 3.0f, fgCol);
                drawMiniArrow ({ cx + hw * 0.92f, cy - hh * 0.85f }, {  0.35f, -0.93f }, 3.0f, fgCol);
            }
            else if (i == 7) // 08 CIRCLE 360 (orbita circular con 2 flechas tangentes)
            {
                const float rad = std::min (hw, hh) * 1.02f;
                p.addCentredArc (cx, cy, rad, rad, 0.0f, -1.25f, 1.25f, true);
                p.addCentredArc (cx, cy, rad, rad, 0.0f,  1.89f, 4.39f, true);
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawMiniArrow ({ cx + rad * 0.95f, cy - rad * 0.30f }, {  0.30f,  0.95f }, 2.9f, fgCol);
                drawMiniArrow ({ cx - rad * 0.95f, cy + rad * 0.30f }, { -0.30f, -0.95f }, 2.9f, fgCol);
            }
            else if (i == 8) // 09 SQUARE (trapezoide/cuadro perimetral del recinto)
            {
                p.startNewSubPath (cx - hw * 0.62f, cy - hh * 0.85f);
                p.lineTo          (cx + hw * 0.62f, cy - hh * 0.85f);
                p.lineTo          (cx + hw * 0.96f, cy + hh * 0.88f);
                p.lineTo          (cx - hw * 0.96f, cy + hh * 0.88f);
                p.closeSubPath();
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.fillEllipse (cx - hw * 0.62f - 1.3f, cy - hh * 0.85f - 1.3f, 2.6f, 2.6f);
                g.fillEllipse (cx + hw * 0.96f - 1.3f, cy + hh * 0.88f - 1.3f, 2.6f, 2.6f);
            }
            else if (i == 9) // 10 V-BLOOM (foco frontal abriendo a base ancha trasera)
            {
                p.startNewSubPath (cx,              cy - hh * 0.90f);
                p.lineTo          (cx + hw * 0.92f, cy + hh * 0.88f);
                p.lineTo          (cx - hw * 0.92f, cy + hh * 0.88f);
                p.closeSubPath();
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.fillEllipse (cx - 1.5f, cy - hh * 0.90f - 1.5f, 3.0f, 3.0f);
                drawMiniArrow ({ cx + hw * 0.92f, cy + hh * 0.88f }, { 0.48f, 0.88f }, 2.9f, fgCol);
            }
            else // 10: INFINITY & 11: ORGANIC DRIFT (curva parametrica exacta!)
            {
                constexpr int N = 48;
                for (int k = 0; k <= N; ++k)
                {
                    const float ph = static_cast<float> (k) / static_cast<float> (N);
                    float nx = 0.0f, ny = 0.0f;
                    ShangriLiveStudioProcessor::evaluateSpatialShape (i, ph, nx, ny);
                    const float px = cx + nx * hw * 0.96f;
                    const float py = cy + ny * hh * 0.96f;
                    if (k == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
                }
                g.setColour (fgCol);
                g.strokePath (p, juce::PathStrokeType (stW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Micro-etiqueta tecnica limpia debajo del icono
            g.setColour (sel ? juce::Colour (0xff78f5d2) : juce::Colour (0xff7b94ad));
            g.setFont (juce::Font (juce::FontOptions (6.4f).withStyle ("Bold")));
            g.drawText (cellLabels[static_cast<size_t> (i)],
                        juce::Rectangle<float> (r.getX() + 1.0f, r.getBottom() - 9.5f, r.getWidth() - 2.0f, 8.5f),
                        juce::Justification::centred);
        }
        else
        {
            const float lx = r.getX() + 14.0f;
            const float cy = r.getCentreY() + 1.5f;
            juce::Path pen;
            pen.startNewSubPath (lx - 3.5f, cy + 4.5f);
            pen.lineTo (lx + 3.5f, cy - 4.5f);
            pen.lineTo (lx + 6.0f, cy - 2.2f);
            pen.lineTo (lx - 1.0f, cy + 6.2f);
            pen.closeSubPath();
            g.setColour (sel ? juce::Colour (0xff78f5d2) : juce::Colour (0xff8ca4bc));
            g.strokePath (pen, juce::PathStrokeType (1.15f));

            g.setColour (sel ? juce::Colour (0xffe8fff8) : juce::Colour (0xffb8cadc));
            g.setFont (juce::Font (juce::FontOptions (8.5f).withStyle ("Bold")));
            g.drawText ("CUSTOM DRAW", r.withTrimmedTop (3.0f).withTrimmedLeft (20.0f), juce::Justification::centred);
        }
    }
}

void MotionShapeSelector::mouseMove (const juce::MouseEvent& e)
{
    const int h = hitTestCell (e.position);
    if (h != hoveredShape) { hoveredShape = h; repaint(); }
}

void MotionShapeSelector::mouseExit (const juce::MouseEvent&)
{
    if (hoveredShape != -1) { hoveredShape = -1; repaint(); }
}

void MotionShapeSelector::mouseDown (const juce::MouseEvent& e)
{
    const int hit = hitTestCell (e.position);
    if (hit >= 0 && shapeAtt)
        shapeAtt->setValueAsCompleteGesture (static_cast<float> (hit));
}

//==============================================================================
// AnalogVuMeter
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
// Live4MicStagePad (Opaco + 15 Hz + Estela 360° Motion en tiempo real)
//==============================================================================
Live4MicStagePad::Live4MicStagePad (ShangriLiveStudioProcessor& proc)
    : processor (proc), apvts (proc.apvts)
{
    setOpaque (true);

    pRoomOn       = apvts.getRawParameterValue ("roomOn");
    pPhaseAlign   = apvts.getRawParameterValue ("phaseAlign");
    pMainStereo   = apvts.getRawParameterValue ("mainStereo");
    pMode         = apvts.getRawParameterValue ("mode");
    pRoom         = apvts.getRawParameterValue ("room");
    pWalls        = apvts.getRawParameterValue ("walls");
    pSource       = apvts.getRawParameterValue ("source");
    pMonitorType  = apvts.getRawParameterValue ("monitorType");
    pPairSpread   = apvts.getRawParameterValue ("pairSpread");


    for (size_t i = 0; i < 4; ++i)
    {
        const juce::String pfx = "mic" + juce::String (static_cast<int> (i) + 1);
        pMicX[i]      = apvts.getRawParameterValue (pfx + "X");
        pMicY[i]      = apvts.getRawParameterValue (pfx + "Y");
        pMicGain[i]   = apvts.getRawParameterValue (pfx + "Gain");
        pMotionMic[i] = apvts.getRawParameterValue ("motionMic" + juce::String (static_cast<int> (i) + 1));
    }

    startTimerHz (24);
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

void Live4MicStagePad::getEffectiveMicCoords (int idx, float& outX, float& outY) const noexcept
{
    const auto i = static_cast<size_t> (std::clamp (idx, 0, 3));
    if (processor.isMotionAnimatorActive())
    {
        processor.getAnimatedMicPos (idx, outX, outY);
    }
    else
    {
        outX = loadP (pMicX[i]);
        outY = loadP (pMicY[i]);
    }
}

Live4MicStagePad::VisualSnapshot Live4MicStagePad::captureSnapshot() const
{
    VisualSnapshot s;
    s.roomOn      = loadP (pRoomOn) >= 0.5f;
    s.phaseSafe   = loadP (pPhaseAlign) >= 0.5f;
    s.mainStereo  = loadP (pMainStereo) >= 0.5f;
    s.motionOn    = processor.isMotionAnimatorActive();
    s.modeIdx     = static_cast<int> (loadP (pMode));
    s.roomIdx     = static_cast<int> (loadP (pRoom));
    s.wallsLive   = static_cast<int> (loadP (pWalls));
    s.sourceIdx   = static_cast<int> (loadP (pSource));
    s.monitorIdx  = static_cast<int> (loadP (pMonitorType));
    s.soloMask    = processor.getSoloMask();
    s.pairSpread  = loadP (pPairSpread);

    std::uint8_t mm = 0;
    for (size_t i = 0; i < 4; ++i)
    {
        if (loadP (pMotionMic[i]) >= 0.5f)
            mm |= static_cast<std::uint8_t> (1u << i);
        getEffectiveMicCoords (static_cast<int> (i), s.x[i], s.y[i]);
        s.g[i] = loadP (pMicGain[i]);
    }
    s.motionMicMask = mm;
    return s;
}

void Live4MicStagePad::timerCallback()
{
    if (! isShowing() || isDragging)
        return;

    const auto cur = captureSnapshot();
    if (cur.modeIdx == 0 && selectedStand == 0)
        setSelectedStand (1);

    if (! snapshotInitialized || cur.staticDiffersFrom (lastSnapshot))
    {
        lastSnapshot = cur;
        snapshotInitialized = true;
        stageStaticDirty = true;
        repaint();
        return;
    }

    if (cur.animatedDiffersFrom (lastSnapshot))
    {
        lastSnapshot = cur;
        const auto curDyn = computeAnimatedDirtyRect();
        const auto dirty  = prevDynBounds.getUnion (curDyn).getIntersection (getLocalBounds());
        prevDynBounds = curDyn;
        if (! dirty.isEmpty())
            repaint (dirty);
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
        stageStaticDirty = true;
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
    stageStaticDirty = true;
    repaint();
}

juce::Point<float> Live4MicStagePad::coordsToStagePos (float mx, float my, int roomIdx, juce::Rectangle<float> area) const noexcept
{
    const auto geom = getVenueGeometry (std::clamp (roomIdx, 0, 2));
    const float yTop  = area.getY() + area.getHeight() * geom.yTopRatio;
    const float yBot  = area.getY() + area.getHeight() * geom.yBotRatio;
    const float sy    = juce::jmap (my, 0.0f, 1.0f, yTop, yBot);
    const float halfW = juce::jmap (my, 0.0f, 1.0f, area.getWidth() * geom.backHalfW, area.getWidth() * geom.frontHalfW);
    return { area.getCentreX() + mx * halfW, sy };
}

juce::Point<float> Live4MicStagePad::getStandBasePos (int idx, juce::Rectangle<float> area) const
{
    float mx = 0.0f, my = 0.0f;
    getEffectiveMicCoords (idx, mx, my);
    return coordsToStagePos (mx, my, static_cast<int> (loadP (pRoom)), area);
}

float Live4MicStagePad::getStandScale (int idx) const
{
    float mx = 0.0f, my = 0.0f;
    getEffectiveMicCoords (idx, mx, my);
    const auto geom = getVenueGeometry (std::clamp (static_cast<int> (loadP (pRoom)), 0, 2));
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
    const float tagW = (idx == 0) ? 128.0f : 108.0f;
    const float tagH = 15.0f;
    const float tagX = std::clamp (base.x - tagW * 0.5f, area.getX() + 4.0f, area.getRight() - tagW - 4.0f);
    const float aboveY = std::max (area.getY() + 26.0f, base.y - vh - 12.0f);

    if (idx <= 1)
    {
        const float haloRy = 8.0f * sc;
        const float belowY = base.y + haloRy + 3.5f;
        const juce::Rectangle<float> cand (tagX, belowY, tagW, tagH);

        const juce::Rectangle<float> srcHudGuard (area.getX() + 4.0f, area.getBottom() - 32.0f, 170.0f, 28.0f);
        const juce::Rectangle<float> selHudGuard (area.getRight() - 200.0f, area.getBottom() - 46.0f, 196.0f, 42.0f);
        const bool collidesBottom = (cand.getBottom() > area.getBottom() - 6.0f)
                                 || cand.intersects (srcHudGuard)
                                 || cand.intersects (selHudGuard);

        if (collidesBottom)
        {
            const float floorAboveBaseY = std::clamp (base.y - haloRy - tagH - 3.5f, area.getY() + area.getHeight() * 0.64f, area.getBottom() - tagH - 6.0f);
            return { tagX, floorAboveBaseY, tagW, tagH };
        }
        return cand;
    }

    return { tagX, aboveY, tagW, tagH };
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

void Live4MicStagePad::drawAmpFallback (juce::Graphics& g, float cx, float floorY, int sourceIdx, int monitorIdx, bool mainStereo, float scale, float alpha) const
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
    else if (sourceIdx == 6)
    {
        drawCabinet (cx, floorY, 72.0f * scale, 66.0f * scale, juce::Colour (0xff171a20), juce::Colour (0xff363d47), 2);
    }
    else if (sourceIdx == 7) // Line / Direct DI fallback
    {
        const float w = 72.0f * scale, h = 24.0f * scale;
        g.setColour (juce::Colour (0xff161b22).withAlpha (alpha));
        g.fillRoundedRectangle (cx - w * 0.5f, floorY - h, w, h, 3.0f * scale);
        g.setColour (juce::Colour (0xff64c2f5).withAlpha (0.85f * alpha));
        g.drawRoundedRectangle (cx - w * 0.5f, floorY - h, w, h, 3.0f * scale, 1.1f);
        g.setColour (juce::Colour (0xffffb85c).withAlpha (0.95f * alpha));
        g.fillEllipse (cx + w * 0.28f, floorY - h * 0.65f, 4.5f * scale, 4.5f * scale);
    }
    else if (sourceIdx == 8) // FRFR Cab fallback (White 12" or Dark 15")
    {
        const bool isBass15 = (monitorIdx == 1);
        const auto bodyCol = isBass15 ? juce::Colour (0xff1c2026) : juce::Colour (0xffe4e8ed);
        const float w = (isBass15 ? 72.0f : 62.0f) * scale;
        const float h = (isBass15 ? 62.0f : 52.0f) * scale;
        if (mainStereo)
        {
            drawCabinet (cx - 42.0f * scale, floorY, w * 0.90f, h * 0.92f, bodyCol, juce::Colour (0xff2b3038), 1);
            drawCabinet (cx + 42.0f * scale, floorY, w * 0.90f, h * 0.92f, bodyCol, juce::Colour (0xff2b3038), 1);
        }
        else
        {
            drawCabinet (cx, floorY, w, h, bodyCol, juce::Colour (0xff2b3038), 1);
        }
    }
    else if (sourceIdx == 9) // PA Line Array + Subs fallback
    {
        // 4 Dual-18 Subs al centro + 2 torres colgantes L/R
        drawCabinet (cx - 32.0f * scale, floorY, 58.0f * scale, 34.0f * scale, juce::Colour (0xff151920), juce::Colour (0xff2c333d), 2);
        drawCabinet (cx + 32.0f * scale, floorY, 58.0f * scale, 34.0f * scale, juce::Colour (0xff151920), juce::Colour (0xff2c333d), 2);
        for (int side : { -1, 1 })
        {
            const float ax = cx + static_cast<float> (side) * 76.0f * scale;
            for (int box = 0; box < 5; ++box)
            {
                const float by = floorY - (54.0f + static_cast<float> (box) * 14.0f) * scale;
                g.setColour (juce::Colour (0xff1a1f27).withAlpha (alpha));
                g.fillRoundedRectangle (ax - 16.0f * scale, by, 32.0f * scale, 11.5f * scale, 2.0f);
                g.setColour (juce::Colour (0xff64c2f5).withAlpha (0.55f * alpha));
                g.drawRoundedRectangle (ax - 16.0f * scale, by, 32.0f * scale, 11.5f * scale, 2.0f, 0.9f);
            }
        }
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

    static const std::array<juce::String, 10> titles {
        "LIVE TIPS: VOCALS (FOH)",
        "LIVE TIPS: DRUMS (ARENA)",
        "LIVE TIPS: ENSEMBLE / BAND",
        "LIVE TIPS: PA / MONITORS",
        "LIVE TIPS: GUITAR MONO",
        "LIVE TIPS: GUITAR STEREO",
        "LIVE TIPS: BASS RIG",
        "LIVE TIPS: LINE / DIRECT (NAM)",
        "LIVE TIPS: FRFR CAB (RIGS)",
        "LIVE TIPS: PA LINE ARRAY + SUBS"
    };

    static const std::array<juce::String, 10> bodies {
        "1. Rock Slap: Enable LIVE CONCERT FX (Slap + Throw, 85-105ms).\n"
        "2. Clean Bloom: Raise STAGE ATTACK so arena swells behind lyrics.\n"
        "3. Close Crush: Use PAR ROUTE = Close Mic for NY punch + open hall.",

        "1. Live Punch: 1:CLOSE Stereo + 2:FOH + El Gringo 55 (5 freqs).\n"
        "2. Transient-Safe Arena: Raise STAGE ATTACK to keep snare crack dry.\n"
        "3. 360 Orbit: Open 360 MOTION tab on Mics 2-4 to swirl the hall!",

        "1. 360 Butterfly: Turn 360 MOTION ON (Infinity) for orbiting synths.\n"
        "2. Floating Phaser: PHASE SAFE OFF + Mic 2 close in F<->B motion.\n"
        "3. Custom Draw: Click CUSTOM DRAW and sketch your own path with mouse!",

        "1. PA Throw: Select JBL PA Wedge + Venue or Stadium.\n"
        "2. Controlled Bounce: Keep FOH PAIR low and DE-MUD enabled.\n"
        "3. Wide Crowd: Blend SHOTGUN L/R for realistic arena dispersion.",

        "1. Stage Bite: 1:CLOSE near cab + El British 73 Drive at 30%.\n"
        "2. Variable Haas: PHASE SAFE OFF, Mic 1 Left + Mic 4 animated F<->B.\n"
        "3. Solo Throw: Enable LIVE CONCERT FX (Arena Throw) on lead parts.",

        "1. Stereo Rig: Enable CLOSE STEREO + open FOH WIDE.\n"
        "2. Arena Wall: Add linked SHOTGUN L/R in Concert or Stadium.\n"
        "3. 360 Swirl: Animate Mics 3+4 with MIRROR ON for balanced motion.",

        "1. Tight Sub: 1:CLOSE centered + Comp SC FILTER ON.\n"
        "2. Live Weight: Subtle FOH PAIR + El Gringo NY 30/60 Hz boost.\n"
        "3. Clean Low-End: Keep PHASE SAFE locked on all stands.",

        "1. Zero Double-Cab: Flat 20Hz-20kHz path for NAM/IR & synths.\n"
        "2. Mono or Stereo: Toggle CLOSE STEREO to match your pedalboard.\n"
        "3. Console + FX Only: Turn STAGE OFF for pure FOH EQ/Comp/Slap.",

        "1. Real Stage FRFR: Choose FRFR Guitar 12\", Bass 15\" or Studio Flat.\n"
        "2. Stereo FRFR Rig: Turn CLOSE STEREO ON for dual FRFR cabinets!\n"
        "3. Off-Axis Smooth: Drag 1:CLOSE sideways to soften digital fizz.",

        "1. Stadium FOH: Massive dual-18 sub coupling + line-array throw.\n"
        "2. Full-Mix Listening: Enable CLOSE STEREO + EQ/Comp bypassed.\n"
        "3. Arena Depth: Raise STAGE ATTACK + SHOTGUN L/R in Stadium 65m."
    };

    const size_t idx = static_cast<size_t> (std::clamp (sourceIdx, 0, 9));
    auto inner = card.reduced (9.0f, 7.0f);

    g.setColour (juce::Colour (0xff7fd4ff));
    g.setFont (juce::Font (juce::FontOptions (9.4f).withStyle ("Bold")));
    g.drawText (titles[idx], inner.removeFromTop (15.0f), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xffdce6f2));
    g.setFont (juce::Font (juce::FontOptions (8.7f)));
    g.drawFittedText (bodies[idx], inner.toNearestInt(), juce::Justification::topLeft, 9);
}

void Live4MicStagePad::drawSingleStand (juce::Graphics& g, int idx, juce::Rectangle<float> area,
                                        int roomIdx, bool roomIsOn, bool mainStereo, float pairW,
                                        float stageAlpha, bool isAnim,
                                        std::array<juce::Rectangle<float>, 4>* placedTags, int* placedCount) const
{
    static const std::array<juce::String, 4> baseNames { "STAGE CLOSE", "FOH PAIR", "SHOTGUN L", "SHOTGUN R" };
    static const std::array<juce::Colour, 4> cols {
        juce::Colour (0xff64c2f5),
        juce::Colour (0xfff2a65a),
        juce::Colour (0xffa8dadc),
        juce::Colour (0xffe8eef5)
    };

    const auto uIdx = static_cast<size_t> (std::clamp (idx, 0, 3));
    float mx = 0.0f, my = 0.0f;
    getEffectiveMicCoords (idx, mx, my);

    const auto base   = coordsToStagePos (mx, my, roomIdx, area);
    const auto geom   = getVenueGeometry (roomIdx);
    const float sc    = juce::jmap (my, 0.0f, 1.0f, geom.minScale, geom.maxScale);
    const float vh    = getStandVisualHeight (idx, sc);
    const float distM = AcousticEngine::computeStandDistanceMeters (roomIdx, mx, my);
    const float alpha = isAnim ? (stageAlpha * 0.44f) : stageAlpha;
    const auto col    = isAnim ? juce::Colour (0xff4ee0b8) : cols[uIdx];
    const bool active = (idx == selectedStand || idx == hoveredStand) && roomIsOn;

    const float haloRx = (active ? 24.0f : 19.0f) * sc;
    const float haloRy = (active ? 8.0f  : 6.0f)  * sc;

    g.setColour (juce::Colours::black.withAlpha ((isAnim ? 0.18f : 0.55f) * alpha));
    g.fillEllipse (base.x - 16.0f * sc, base.y - 4.0f * sc, 32.0f * sc, 9.0f * sc);

    if (isAnim)
    {
        g.setColour (col.withAlpha (0.20f * stageAlpha));
        g.fillEllipse (base.x - haloRx * 1.18f, base.y - haloRy * 1.18f, haloRx * 2.36f, haloRy * 2.36f);
        g.setColour (col.withAlpha ((active ? 0.90f : 0.65f) * stageAlpha));
        g.drawEllipse (base.x - haloRx, base.y - haloRy, haloRx * 2.0f, haloRy * 2.0f, active ? 1.7f : 1.2f);
    }
    else
    {
        g.setColour (col.withAlpha ((active ? 0.28f : 0.14f) * alpha));
        g.fillEllipse (base.x - haloRx, base.y - haloRy, haloRx * 2.0f, haloRy * 2.0f);
        g.setColour (col.withAlpha ((active ? 0.90f : 0.58f) * alpha));
        g.drawEllipse (base.x - haloRx, base.y - haloRy, haloRx * 2.0f, haloRy * 2.0f, active ? 1.7f : 1.0f);
    }

    const auto& mImg = isAnim
                         ? (assets->getMicHoloImage (idx).isValid() ? assets->getMicHoloImage (idx) : assets->micImgs[uIdx])
                         : assets->micImgs[uIdx];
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

    const float tagVis = isAnim ? (stageAlpha * 0.64f) : stageAlpha;
    auto tagRect = getStandTagRect (idx, area);
    if (placedTags != nullptr && placedCount != nullptr)
    {
        const float nudgeStep = (idx <= 1) ? 16.5f : -16.5f;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            bool hit = false;
            for (int p = 0; p < *placedCount; ++p)
            {
                if (tagRect.expanded (2.0f, 1.0f).intersects ((*placedTags)[static_cast<size_t> (p)]))
                {
                    hit = true;
                    break;
                }
            }
            if (! hit) break;
            const float nextY = tagRect.getY() + nudgeStep;
            if (nextY >= area.getY() + 25.0f && nextY + tagRect.getHeight() <= area.getBottom() - 6.0f)
                tagRect.setY (nextY);
            else
                tagRect.setY (std::clamp (tagRect.getY() - nudgeStep, area.getY() + 25.0f, area.getBottom() - tagRect.getHeight() - 6.0f));
        }
        if (*placedCount < 4)
            (*placedTags)[static_cast<size_t> ((*placedCount)++)] = tagRect;
    }

    g.setColour (juce::Colour (0xff0e1218).withAlpha (0.90f * tagVis));
    g.fillRoundedRectangle (tagRect, 3.0f);
    g.setColour (col.withAlpha ((active ? 1.0f : 0.90f) * tagVis));
    g.drawRoundedRectangle (tagRect, 3.0f, active ? 1.4f : 0.85f);
    g.setFont (juce::Font (juce::FontOptions (8.3f).withStyle ("Bold")));
    g.drawText (tag, tagRect.toNearestInt(), juce::Justification::centred);
}

juce::Rectangle<int> Live4MicStagePad::computeAnimatedDirtyRect() const
{
    const auto area = getLocalBounds().toFloat().reduced (2.0f);
    const bool roomIsOn = loadP (pRoomOn) >= 0.5f;
    const bool motionActive = roomIsOn && processor.isMotionAnimatorActive();
    if (! motionActive) return {};

    const int modeIdx = static_cast<int> (loadP (pMode));
    const int roomIdx = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const float pairW = loadP (pPairSpread);

    std::uint8_t effectiveMask = processor.getSoloMask();
    if (modeIdx == 0) effectiveMask &= static_cast<std::uint8_t> (~0x01u);
    const bool anySolo = (effectiveMask != 0);

    juce::Rectangle<float> u;
    bool hasAny = false;
    auto addRect = [&] (juce::Rectangle<float> r)
    {
        if (! hasAny) { u = r; hasAny = true; }
        else          { u = u.getUnion (r); }
    };

    for (int idx = 0; idx < 4; ++idx)
    {
        const auto uIdx = static_cast<size_t> (idx);
        if (loadP (pMotionMic[uIdx]) < 0.5f) continue;
        if (modeIdx == 0 && idx == 0) continue;
        if (anySolo && (((effectiveMask >> idx) & 0x01u) == 0)) continue;
        if (loadP (pMicGain[uIdx]) <= 0.005f) continue;

        float mx = 0.0f, my = 0.0f;
        getEffectiveMicCoords (idx, mx, my);
        const auto base = coordsToStagePos (mx, my, roomIdx, area);
        const auto geom = getVenueGeometry (roomIdx);
        const float sc  = juce::jmap (my, 0.0f, 1.0f, geom.minScale, geom.maxScale);
        const float vh  = getStandVisualHeight (idx, sc);
        const float halfW = std::max (vh * 0.55f * (idx == 1 ? std::max (1.0f, pairW) : 1.0f), 32.0f * sc);
        const float baseYOff = (idx >= 2) ? (12.0f * sc) : (8.0f * sc);

        addRect ({ base.x - halfW, base.y - vh - 4.0f, halfW * 2.0f, vh + baseYOff + 14.0f * sc });
        addRect (getStandTagRect (idx, area).expanded (4.0f));
    }

    if (linkShotguns && loadP (pMicGain[2]) > 0.005f && loadP (pMicGain[3]) > 0.005f
        && (loadP (pMotionMic[2]) >= 0.5f || loadP (pMotionMic[3]) >= 0.5f))
    {
        const auto p3 = getStandBasePos (2, area);
        const auto p4 = getStandBasePos (3, area);
        addRect (juce::Rectangle<float>::leftTopRightBottom (
            std::min (p3.x, p4.x) - 4.0f, std::min (p3.y, p4.y) - 4.0f,
            std::max (p3.x, p4.x) + 4.0f, std::max (p3.y, p4.y) + 4.0f));
    }

    // HUD SELECTED (esquina inferior derecha) se actualiza si el atril seleccionado esta en movimiento
    const int hudStand = (modeIdx == 0 && selectedStand == 0) ? 1 : selectedStand;
    if (loadP (pMotionMic[static_cast<size_t> (hudStand)]) >= 0.5f)
        addRect ({ area.getRight() - 198.0f, area.getBottom() - 44.0f, 192.0f, 39.0f });

    return hasAny ? u.expanded (6.0f).getSmallestIntegerContainer().getIntersection (getLocalBounds()) : juce::Rectangle<int>();
}

void Live4MicStagePad::renderStageStaticScene (juce::Graphics& g, int cw, int ch)
{
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    placedStaticTagCount = 0;

    g.fillAll (juce::Colour (0xff12161e));

    auto area = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (cw), static_cast<float> (ch)).reduced (2.0f);
    const bool roomIsOn   = loadP (pRoomOn) >= 0.5f;
    const int modeIdx     = static_cast<int> (loadP (pMode));
    const int roomIdx     = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const int wallsLive   = static_cast<int> (loadP (pWalls));
    const int sourceIdx   = std::clamp (static_cast<int> (loadP (pSource)), 0, 9);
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
    const bool isCabinetSource = (sourceIdx >= 4 && sourceIdx != 9);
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

    // Dibujo de la fuente sobre el escenario (usando Lazy Getters!)
    if (sourceIdx < 7)
    {
        const auto sIdx = static_cast<size_t> (sourceIdx);
        const auto& srcImg = assets->getSourceImage (sourceIdx);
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
            drawAmpFallback (g, srcFloorX, srcFloorY + 4.0f, sourceIdx, monitorIdx, mainStereo, roomScale, stageAlpha);
        }
    }
    else if (sourceIdx == 7) // Line / Direct apoyado sobre la tarima
    {
        const float deckRatio = isStadium ? 0.544f : (isConcert ? 0.596f : 0.602f);
        const float deckY     = area.getY() + area.getHeight() * deckRatio;
        const auto& lineImg   = assets->getLineDirectImage();
        if (lineImg.isValid())
        {
            const float drawH  = area.getHeight() * 0.056f * roomScale;
            const float aspect = static_cast<float> (lineImg.getWidth()) / std::max (1.0f, static_cast<float> (lineImg.getHeight()));
            const float drawW  = drawH * aspect;
            g.setColour (juce::Colours::black.withAlpha (0.42f * stageAlpha));
            g.fillEllipse (srcFloorX - drawW * 0.50f, deckY - 3.2f, drawW, 5.2f);
            g.setOpacity (stageAlpha);
            g.drawImage (lineImg, juce::Rectangle<float> (srcFloorX - drawW * 0.5f, deckY - drawH, drawW, drawH),
                         juce::RectanglePlacement::stretchToFit);
            g.setOpacity (1.0f);
        }
        else
        {
            drawAmpFallback (g, srcFloorX, deckY, 7, monitorIdx, mainStereo, roomScale * 0.50f, stageAlpha);
        }
    }
    else if (sourceIdx == 8) // FRFR Cab apoyado sobre la tarima
    {
        const float deckRatio = isStadium ? 0.544f : (isConcert ? 0.596f : 0.600f);
        const float deckY     = area.getY() + area.getHeight() * deckRatio;
        const bool isBass15   = (monitorIdx == 1);
        const auto& frfrImg   = isBass15
            ? (assets->getFrfrBassImage().isValid() ? assets->getFrfrBassImage() : assets->getFrfrGuitarImage())
            : (assets->getFrfrGuitarImage().isValid() ? assets->getFrfrGuitarImage() : assets->getFrfrBassImage());
        if (frfrImg.isValid())
        {
            const float frfrScale = isStadium ? (roomScale * 0.92f) : (isConcert ? (roomScale * 0.80f) : (roomScale * 0.78f));
            const float drawH     = area.getHeight() * (isBass15 ? 0.185f : 0.155f) * frfrScale;
            const float aspect    = static_cast<float> (frfrImg.getWidth()) / std::max (1.0f, static_cast<float> (frfrImg.getHeight()));
            const float drawW     = drawH * aspect;

            auto drawOneFrfr = [&] (float cxPos, float dw, float dh)
            {
                g.setColour (juce::Colours::black.withAlpha (0.44f * stageAlpha));
                g.fillEllipse (cxPos - dw * 0.52f, deckY - 3.6f, dw * 1.04f, 6.2f);
                g.setOpacity (stageAlpha);
                g.drawImage (frfrImg, juce::Rectangle<float> (cxPos - dw * 0.5f, deckY - dh, dw, dh),
                             juce::RectanglePlacement::stretchToFit);
                g.setOpacity (1.0f);
            };

            if (mainStereo)
            {
                const float gapX = drawW * 0.64f;
                drawOneFrfr (srcFloorX - gapX, drawW * 0.90f, drawH * 0.90f);
                drawOneFrfr (srcFloorX + gapX, drawW * 0.90f, drawH * 0.90f);
            }
            else
            {
                drawOneFrfr (srcFloorX, drawW, drawH);
            }
        }
        else
        {
            drawAmpFallback (g, srcFloorX, deckY, 8, monitorIdx, mainStereo, roomScale * 0.82f, stageAlpha);
        }
    }
    else if (sourceIdx == 9) // PA Line Array + Subs
    {
        const auto& paImg = assets->getPaLineArrayImage();
        if (paImg.isValid())
        {
            const float paScale = isStadium ? 0.58f : (isConcert ? 0.64f : 0.74f);
            const float yNudge  = isStadium ? 4.0f : (isConcert ? 8.0f : 10.0f);
            const float drawH   = area.getHeight() * 0.52f * paScale;
            const float aspect  = static_cast<float> (paImg.getWidth()) / std::max (1.0f, static_cast<float> (paImg.getHeight()));
            const float drawW   = drawH * aspect;
            g.setColour (juce::Colours::black.withAlpha (0.42f * stageAlpha));
            g.fillEllipse (srcFloorX - drawW * 0.34f, srcFloorY + yNudge - 5.5f, drawW * 0.68f, 9.0f);
            g.setOpacity (stageAlpha);
            g.drawImage (paImg, juce::Rectangle<float> (srcFloorX - drawW * 0.5f, srcFloorY - drawH + yNudge, drawW, drawH),
                         juce::RectanglePlacement::stretchToFit);
            g.setOpacity (1.0f);
        }
        else
        {
            drawAmpFallback (g, srcFloorX, srcFloorY + 4.0f, 9, monitorIdx, mainStereo, roomScale, stageAlpha);
        }
    }

    static const std::array<juce::String, 10> srcLabels {
        "SOURCE: VOCALS", "SOURCE: DRUMS", "SOURCE: ENSEMBLE", "PA / MONITORS",
        "GUITAR CAB (MONO)", "GUITAR CAB (STEREO)", "BASS AMP (LOW END)",
        "LINE / DIRECT", "FRFR CAB", "PA LINE ARRAY + SUBS"
    };
    juce::String srcLbl = srcLabels[static_cast<size_t> (sourceIdx)];
    if (sourceIdx == 3)
        srcLbl = (monitorIdx == 0 ? "PA: ALTEC MAIN" : (monitorIdx == 1 ? "PA: NS-10 NEAR" : "PA: JBL WEDGE"));
    else if (sourceIdx == 7)
        srcLbl = mainStereo ? "LINE / DIRECT (ST)" : "LINE / DIRECT (MONO)";
    else if (sourceIdx == 8)
        srcLbl = (monitorIdx == 0 ? "FRFR: GUITAR 12\"" : (monitorIdx == 1 ? "FRFR: BASS 15\"" : "FRFR: STUDIO FLAT"));

    const bool motionActive = roomIsOn && processor.isMotionAnimatorActive();
    const bool linkStatic = linkShotguns && roomIsOn
                         && loadP (pMicGain[2]) > 0.005f && loadP (pMicGain[3]) > 0.005f
                         && ! (motionActive && (loadP (pMotionMic[2]) >= 0.5f || loadP (pMotionMic[3]) >= 0.5f));
    if (linkStatic)
    {
        const auto p3 = getStandBasePos (2, area);
        const auto p4 = getStandBasePos (3, area);
        g.setColour (juce::Colour (0xff64c2f5).withAlpha (0.55f));
        float dash[2] = { 4.0f, 4.0f };
        g.drawDashedLine (juce::Line<float> (p3, p4), dash, 2, 1.3f);
    }

    // Dibuja UNICAMENTE los atriles estacionarios en la capa estatica (los animados se dibujan en vivo encima!)
    std::array<int, 4> order { 0, 1, 2, 3 };
    std::sort (order.begin(), order.end(), [this] (int a, int b)
    {
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        getEffectiveMicCoords (a, ax, ay);
        getEffectiveMicCoords (b, bx, by);
        return ay < by;
    });

    std::uint8_t effectiveMask = processor.getSoloMask();
    if (modeIdx == 0) effectiveMask &= static_cast<std::uint8_t> (~0x01u);
    const bool anySolo = (effectiveMask != 0);

    for (int idx : order)
    {
        const auto uIdx = static_cast<size_t> (idx);
        const bool isAnim = motionActive && (loadP (pMotionMic[uIdx]) >= 0.5f);
        if (isAnim) continue; // Los atriles animados se pintan en la pasada dinamica!

        const float gain = loadP (pMicGain[uIdx]);
        if (gain <= 0.005f || (anySolo && (((effectiveMask >> idx) & 0x01u) == 0)) || (modeIdx == 0 && idx == 0))
            continue;

        drawSingleStand (g, idx, area, roomIdx, roomIsOn, mainStereo, pairW, stageAlpha, false,
                         &placedStaticTags, &placedStaticTagCount);
    }

    // Etiqueta SOURCE en la esquina inferior izquierda
    {
        const juce::Rectangle<float> srcHud (area.getX() + 8.0f, area.getBottom() - 28.0f, 162.0f, 21.0f);
        g.setColour (juce::Colour (0xff0e1218).withAlpha (0.88f * stageAlpha));
        g.fillRoundedRectangle (srcHud, 4.0f);
        g.setColour (juce::Colour (0xff5cb8ed).withAlpha (0.82f * stageAlpha));
        g.drawRoundedRectangle (srcHud, 4.0f, 1.0f);
        g.setColour (juce::Colour (0xffeef6ff).withAlpha (0.96f * stageAlpha));
        g.setFont (juce::Font (juce::FontOptions (8.5f).withStyle ("Bold")));
        g.drawText (srcLbl, srcHud.toNearestInt(), juce::Justification::centred);
    }

    g.restoreState();

    // Borde exterior + barra superior de titulo/fase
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

void Live4MicStagePad::rebuildStageStaticCache (int w, int h)
{
    const int cw = std::max (1, w);
    const int ch = std::max (1, h);
    constexpr int retinaScale = 2;

    if (! stageStaticCache.isValid() || stageStaticW != cw || stageStaticH != ch)
        stageStaticCache = juce::Image (juce::Image::RGB, cw * retinaScale, ch * retinaScale, false);

    juce::Graphics g (stageStaticCache);
    g.addTransform (juce::AffineTransform::scale (static_cast<float> (retinaScale)));
    renderStageStaticScene (g, cw, ch);

    stageStaticW = cw;
    stageStaticH = ch;
    stageStaticDirty = false;
    prevDynBounds = computeAnimatedDirtyRect();
}

void Live4MicStagePad::paint (juce::Graphics& g)
{
    const int w = getWidth();
    const int h = getHeight();
    if (w <= 0 || h <= 0) return;

    // 1. Durante arrastre: dibujo GPU directo a 60 Hz sin reconstruir cache 2x!
    if (isDragging)
    {
        renderStageStaticScene (g, w, h);
    }
    else
    {
        if (stageStaticDirty || ! stageStaticCache.isValid() || stageStaticW != w || stageStaticH != h)
            rebuildStageStaticCache (w, h);
        g.drawImage (stageStaticCache, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    }

    auto area = getLocalBounds().toFloat().reduced (2.0f);
    const bool roomIsOn   = loadP (pRoomOn) >= 0.5f;
    const int modeIdx     = static_cast<int> (loadP (pMode));
    const int roomIdx     = std::clamp (static_cast<int> (loadP (pRoom)), 0, 2);
    const int sourceIdx   = std::clamp (static_cast<int> (loadP (pSource)), 0, 9);
    const bool mainStereo = loadP (pMainStereo) >= 0.5f;
    const float pairW     = loadP (pPairSpread);
    const float stageAlpha = roomIsOn ? 1.0f : 0.35f;
    const bool motionActive = roomIsOn && processor.isMotionAnimatorActive();

    juce::Path clip;
    clip.addRoundedRectangle (area, 6.0f);
    g.saveState();
    g.reduceClipRegion (clip);

    // 2. Solo dibuja los atriles en movimiento (360° Motion holograficos) + linea LINK si uno de 3/4 se mueve
    if (motionActive)
    {
        if (linkShotguns && loadP (pMicGain[2]) > 0.005f && loadP (pMicGain[3]) > 0.005f
            && (loadP (pMotionMic[2]) >= 0.5f || loadP (pMotionMic[3]) >= 0.5f))
        {
            const auto p3 = getStandBasePos (2, area);
            const auto p4 = getStandBasePos (3, area);
            g.setColour (juce::Colour (0xff4ee0b8).withAlpha (0.52f));
            float dash[2] = { 4.0f, 4.0f };
            g.drawDashedLine (juce::Line<float> (p3, p4), dash, 2, 1.3f);
        }

        std::array<int, 4> order { 0, 1, 2, 3 };
        std::sort (order.begin(), order.end(), [this] (int a, int b)
        {
            float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
            getEffectiveMicCoords (a, ax, ay);
            getEffectiveMicCoords (b, bx, by);
            return ay < by;
        });

        std::uint8_t effectiveMask = processor.getSoloMask();
        if (modeIdx == 0) effectiveMask &= static_cast<std::uint8_t> (~0x01u);
        const bool anySolo = (effectiveMask != 0);

        auto animPlacedTags = placedStaticTags;
        int  animPlacedCount = placedStaticTagCount;

        for (int idx : order)
        {
            const auto uIdx = static_cast<size_t> (idx);
            if (loadP (pMotionMic[uIdx]) < 0.5f) continue;

            const float gain = loadP (pMicGain[uIdx]);
            if (gain <= 0.005f || (anySolo && (((effectiveMask >> idx) & 0x01u) == 0)) || (modeIdx == 0 && idx == 0))
                continue;

            drawSingleStand (g, idx, area, roomIdx, roomIsOn, mainStereo, pairW, stageAlpha, true,
                             &animPlacedTags, &animPlacedCount);
        }
    }

    // 3. HUD SELECTED (esquina inferior derecha — dinamico para reflejar DIST/PAN en tiempo real)
    if (roomIsOn)
    {
        static const std::array<juce::String, 4> baseNames { "STAGE CLOSE", "FOH PAIR", "SHOTGUN L", "SHOTGUN R" };
        static const std::array<juce::Colour, 4> cols {
            juce::Colour (0xff64c2f5),
            juce::Colour (0xfff2a65a),
            juce::Colour (0xffa8dadc),
            juce::Colour (0xffe8eef5)
        };

        const int hudStand = (modeIdx == 0 && selectedStand == 0) ? 1 : selectedStand;
        const auto uHud = static_cast<size_t> (hudStand);
        float selX = 0.0f, selY = 0.0f;
        getEffectiveMicCoords (hudStand, selX, selY);
        const float selDist = AcousticEngine::computeStandDistanceMeters (roomIdx, selX, selY);

        juce::String panStr = "CENTER";
        const int panPct = std::clamp (static_cast<int> (std::round (std::abs (selX) * 100.0f)), 0, 100);
        if (selX < -0.02f && panPct > 0) panStr = juce::String (panPct) + "% L";
        else if (selX > 0.02f && panPct > 0) panStr = juce::String (panPct) + "% R";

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
        stageStaticDirty = true;
        setMouseCursor (hoveredStand >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void Live4MicStagePad::mouseExit (const juce::MouseEvent&)
{
    if (hoveredStand != -1) { hoveredStand = -1; stageStaticDirty = true; repaint(); }
    if (! isDragging) setMouseCursor (juce::MouseCursor::NormalCursor);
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

    const auto baseX = loadP (pMicX[static_cast<size_t> (selectedStand)]);
    const auto baseY = loadP (pMicY[static_cast<size_t> (selectedStand)]);
    const auto currentBase = coordsToStagePos (baseX, baseY, static_cast<int> (loadP (pRoom)), area);

    dragStartBase = currentBase;
    dragAxisLock = 0;
    if (dist < 48.0f)
        dragOffset = currentBase - e.position;
    else
    {
        dragOffset = { 0.0f, 0.0f };
        dragStartBase = e.position;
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
    auto targetBase = e.position + dragOffset;

    if (e.mods.isShiftDown())
    {
        const float dx = std::abs (targetBase.x - dragStartBase.x);
        const float dy = std::abs (targetBase.y - dragStartBase.y);
        if (dragAxisLock == 0 && (dx > 4.0f || dy > 4.0f))
            dragAxisLock = (dx >= dy) ? 1 : 2;
        if (dragAxisLock == 1)      targetBase.y = dragStartBase.y;
        else if (dragAxisLock == 2) targetBase.x = dragStartBase.x;
    }
    else
    {
        dragAxisLock = 0;
    }

    updateStandFromBasePoint (selectedStand, targetBase, area);
}

void Live4MicStagePad::mouseUp (const juce::MouseEvent& e)
{
    isDragging = false;
    dragAxisLock = 0;
    endDragGesture();
    lastSnapshot = captureSnapshot();
    snapshotInitialized = true;
    stageStaticDirty = true;
    repaint();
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

    lastSnapshot = captureSnapshot();
    snapshotInitialized = true;
    if (! isDragging)
        stageStaticDirty = true;
    repaint();
}

//==============================================================================
// ShangriLiveStudioEditor
//==============================================================================
ShangriLiveStudioEditor::ShangriLiveStudioEditor (ShangriLiveStudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), vuMeter (p), roomPad (p),
      motionPad (p), motionShapeSelector (p.apvts),
      eqHpfKnob      (p.apvts),
      eqLowDualKnob  (p.apvts, "LOW",  "Hz", "eqLow",  "eqLowFreq",  { "35", "60", "110", "220", "300" }),
      eqMidDualKnob  (p.apvts, "MID",  "Hz", "eqMid",  "eqMidFreq",  { "360", "700", "1.6k", "3.2k", "4.8k" }),
      eqHighDualKnob (p.apvts, "HIGH", "Hz", "eqHigh", "eqHighFreq", { "8k", "10k", "12k", "16k", "20k" })
{
    setOpaque (true);
    setLookAndFeel (&metalLAF);
    canvasRoot.onPaint = [this] (juce::Graphics& g)
    {
        const int logH = (viewMode == LiveViewMode::Rack) ? 470 : 790;
        const auto& bgImg = assets->getOrCreateEditorBg (1260, logH, viewMode);
        g.drawImage (bgImg, juce::Rectangle<float> (0.0f, 0.0f, 1260.0f, static_cast<float> (logH)), juce::RectanglePlacement::stretchToFit);
    };
    canvasRoot.setBounds (0, 0, 1260, 790);
    addAndMakeVisible (canvasRoot);

    pMode       = audioProcessor.apvts.getRawParameterValue ("mode");
    pSource     = audioProcessor.apvts.getRawParameterValue ("source");
    pRoom       = audioProcessor.apvts.getRawParameterValue ("room");
    pRoomOn     = audioProcessor.apvts.getRawParameterValue ("roomOn");
    pEqSlotOn[0]   = audioProcessor.apvts.getRawParameterValue ("eqOn");
    pEqSlotType[0] = audioProcessor.apvts.getRawParameterValue ("eqType");
    for (int m = 2; m <= 4; ++m)
    {
        const auto sIdx = static_cast<size_t> (m - 1);
        const juce::String pfx = "eqMic" + juce::String (m);
        pEqSlotOn[sIdx]   = audioProcessor.apvts.getRawParameterValue (pfx + "On");
        pEqSlotType[sIdx] = audioProcessor.apvts.getRawParameterValue (pfx + "Type");
    }
    pChamberOn   = audioProcessor.apvts.getRawParameterValue ("chamberOn");
    pChamberType = audioProcessor.apvts.getRawParameterValue ("chamberType");
    pMotionOn     = audioProcessor.apvts.getRawParameterValue ("motionOn");
    pMotionMode   = audioProcessor.apvts.getRawParameterValue ("motionMode");
    pMotionMirror = audioProcessor.apvts.getRawParameterValue ("motionMirror");
    pMotionSync   = audioProcessor.apvts.getRawParameterValue ("motionSync");

    canvasRoot.addAndMakeVisible (vuMeter);
    canvasRoot.addAndMakeVisible (roomPad);

    roomPad.onSelectedStandChanged = [this] (int selIdx) { updateSelectedStandButtonsUI (selIdx); };

    presetLbl.setText ("PRESET", juce::dontSendNotification);
    presetLbl.setColour (juce::Label::textColourId, juce::Colour (0xff64c2f5));
    presetLbl.setFont (juce::Font (juce::FontOptions (9.4f).withStyle ("Bold")));
    canvasRoot.addAndMakeVisible (presetLbl);

    prevPresetBtn.onClick = [this] { stepPreset (-1); };
    nextPresetBtn.onClick = [this] { stepPreset (1); };
    presetMenuBtn.onClick = [this] { showPresetPackMenu(); };
    canvasRoot.addAndMakeVisible (prevPresetBtn);
    canvasRoot.addAndMakeVisible (presetBox);
    canvasRoot.addAndMakeVisible (nextPresetBtn);
    canvasRoot.addAndMakeVisible (presetMenuBtn);

    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id > 0)
            selectPresetByMenuId (id);
    };

    const juce::String savedPresetPath = audioProcessor.apvts.state.getProperty ("currentPresetPath").toString();
    const int savedPresetIdx = static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0));
    rebuildPresetMenu (savedPresetPath, savedPresetIdx);

    abABtn.setClickingTogglesState (false);
    abBBtn.setClickingTogglesState (false);
    abABtn.onClick    = [this] { audioProcessor.selectAbSlot (0); updateAbButtonsUI(); motionPad.repaint(); };
    abBBtn.onClick    = [this] { audioProcessor.selectAbSlot (1); updateAbButtonsUI(); motionPad.repaint(); };
    abCopyBtn.onClick = [this] { audioProcessor.copyActiveAbToOther(); updateAbButtonsUI(); };
    canvasRoot.addAndMakeVisible (abABtn);
    canvasRoot.addAndMakeVisible (abBBtn);
    canvasRoot.addAndMakeVisible (abCopyBtn);


    const bool savedMono = static_cast<bool> (audioProcessor.apvts.state.getProperty ("monoCheck", false));
    monoCheckBtn.setToggleState (savedMono, juce::dontSendNotification);
    audioProcessor.setMonoCheck (savedMono);
    monoCheckBtn.onClick = [this]
    {
        const bool m = monoCheckBtn.getToggleState();
        audioProcessor.setMonoCheck (m);
        audioProcessor.apvts.state.setProperty ("monoCheck", m, nullptr);
    };
    canvasRoot.addAndMakeVisible (monoCheckBtn);

    const bool savedIoLock = static_cast<bool> (audioProcessor.apvts.state.getProperty ("ioLock", false));
    ioLockBtn.setToggleState (savedIoLock, juce::dontSendNotification);
    ioLockBtn.onClick = [this]
    {
        audioProcessor.apvts.state.setProperty ("ioLock", ioLockBtn.getToggleState(), nullptr);
    };
    canvasRoot.addAndMakeVisible (ioLockBtn);

    const bool savedSnap = static_cast<bool> (audioProcessor.apvts.state.getProperty ("snapCenter", true));
    snapCenterBtn.setToggleState (savedSnap, juce::dontSendNotification);
    roomPad.setSnapToCenter (savedSnap);
    snapCenterBtn.onClick = [this]
    {
        const bool st = snapCenterBtn.getToggleState();
        roomPad.setSnapToCenter (st);
        audioProcessor.apvts.state.setProperty ("snapCenter", st, nullptr);
    };
    canvasRoot.addAndMakeVisible (snapCenterBtn);

    const bool savedLink = static_cast<bool> (audioProcessor.apvts.state.getProperty ("link34", true));
    link34Btn.setToggleState (savedLink, juce::dontSendNotification);
    roomPad.setLinkShotguns (savedLink);
    link34Btn.onClick = [this]
    {
        const bool st = link34Btn.getToggleState();
        roomPad.setLinkShotguns (st);
        audioProcessor.apvts.state.setProperty ("link34", st, nullptr);
        updateEqSlotHeaderUI();
    };
    canvasRoot.addAndMakeVisible (link34Btn);

    centerSelBtn.onClick = [this] { roomPad.centerStand (roomPad.getSelectedStand()); };
    canvasRoot.addAndMakeVisible (centerSelBtn);

    hqModeBtn.onClick = [this] { updateHqModeButtonText(); };
    canvasRoot.addAndMakeVisible (hqModeBtn);

    tipsBtn.setClickingTogglesState (true);
    tipsBtn.onClick = [this] { roomPad.setShowTipsOverlay (tipsBtn.getToggleState()); };
    canvasRoot.addAndMakeVisible (tipsBtn);

    for (auto* vb : { &viewRackBtn, &viewStudioBtn, &viewStageBtn })
    {
        vb->getProperties().set ("consoleKeycap", true);
        vb->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9eb4cc));
        vb->setColour (juce::TextButton::textColourOnId,  juce::Colour (0xffe8fff8));
    }
    viewRackBtn.onClick   = [this] { setViewMode (LiveViewMode::Rack); };
    viewStudioBtn.onClick = [this] { setViewMode (LiveViewMode::Studio); };
    viewStageBtn.onClick  = [this] { setViewMode (LiveViewMode::Stage); };
    canvasRoot.addAndMakeVisible (viewRackBtn);
    canvasRoot.addAndMakeVisible (viewStudioBtn);
    canvasRoot.addAndMakeVisible (viewStageBtn);

    rackStageBtn.getProperties().set ("mintAccent", true);
    rackStageBtn.onClick = [this]
    {
        if (auto* p = audioProcessor.apvts.getParameter ("roomOn"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (rackStageBtn.getToggleState() ? 1.0f : 0.0f);
            p->endChangeGesture();
        }
        updateRackStageStatusUI();
    };
    canvasRoot.addAndMakeVisible (rackStageBtn);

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
            roomPad.invalidateStage();
        };
        canvasRoot.addAndMakeVisible (b);
    };
    setupSolo (solo1Btn, 0);
    setupSolo (solo2Btn, 1);
    setupSolo (solo3Btn, 2);
    setupSolo (solo4Btn, 3);

    canvasRoot.addAndMakeVisible (phaseAlignBtn);
    canvasRoot.addAndMakeVisible (phaseInvBtn);
    canvasRoot.addAndMakeVisible (liveFxBtn);
    roomOnBtn.getProperties().set ("mintAccent", true);
    canvasRoot.addAndMakeVisible (roomDeMudBtn);
    canvasRoot.addAndMakeVisible (mainStereoBtn);
    canvasRoot.addAndMakeVisible (roomOnBtn);
    canvasRoot.addAndMakeVisible (chamberOnBtn);
    canvasRoot.addAndMakeVisible (eqOnBtn);
    canvasRoot.addAndMakeVisible (compOnBtn);
    canvasRoot.addAndMakeVisible (compScLinkBtn);
    canvasRoot.addAndMakeVisible (compScFiltBtn);
    canvasRoot.addAndMakeVisible (parCompOnBtn);

    // Pestanas panel derecho (intercambio visual limpio sin apagar audio!)
    chambersTabBtn.onClick = [this] { setRightPanelTab (0); };
    motionTabBtn.onClick   = [this] { setRightPanelTab (1); };
    canvasRoot.addAndMakeVisible (chambersTabBtn);
    canvasRoot.addAndMakeVisible (motionTabBtn);

    // Controles 360° MOTION con teclas oscuras hardware FOH + micro-LED menta
    motionOnBtn.getProperties().set ("mintAccent", true);
    motionRevBtn.getProperties().set ("mintAccent", true);
    motionRetrigBtn.getProperties().set ("mintAccent", true);
    motionSyncBtn.getProperties().set ("mintAccent", true);

    auto styleKeycapBtn = [] (juce::TextButton& b)
    {
        b.getProperties().set ("consoleKeycap", true);
        b.setColour (juce::TextButton::textColourOnId,  juce::Colour (0xffe8fff8));
        b.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9eb4cc));
    };
    styleKeycapBtn (motionModeBtn);
    styleKeycapBtn (motionMirrorBtn);

    motionModeBtn.setClickingTogglesState (false);
    motionModeBtn.onClick = [this]
    {
        if (auto* mp = audioProcessor.apvts.getParameter ("motionMode"))
        {
            const int cur  = pMotionMode != nullptr ? static_cast<int> (pMotionMode->load (std::memory_order_relaxed)) : 0;
            const int next = (cur + 1) % 2;
            mp->beginChangeGesture();
            mp->setValueNotifyingHost (mp->convertTo0to1 (static_cast<float> (next)));
            mp->endChangeGesture();
            updateMotionModeUI (next);
        }
    };

    motionMirrorBtn.setClickingTogglesState (false);
    motionMirrorBtn.onClick = [this]
    {
        if (auto* mirP = audioProcessor.apvts.getParameter ("motionMirror"))
        {
            const int cur  = pMotionMirror != nullptr ? static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)) : 0;
            const int next = (cur + 1) % 3;
            mirP->beginChangeGesture();
            mirP->setValueNotifyingHost (mirP->convertTo0to1 (static_cast<float> (next)));
            mirP->endChangeGesture();
            updateMotionMirrorUI (next);
        }
    };

    for (auto* mb : { &motionMic1Btn, &motionMic2Btn, &motionMic3Btn, &motionMic4Btn })
    {
        mb->setClickingTogglesState (true);
        styleKeycapBtn (*mb);
        canvasRoot.addAndMakeVisible (*mb);
    }
    canvasRoot.addAndMakeVisible (motionOnBtn);
    canvasRoot.addAndMakeVisible (motionModeBtn);
    canvasRoot.addAndMakeVisible (motionMirrorBtn);
    canvasRoot.addAndMakeVisible (motionPad);
    canvasRoot.addAndMakeVisible (motionShapeSelector);
    canvasRoot.addAndMakeVisible (motionRevBtn);
    canvasRoot.addAndMakeVisible (motionRetrigBtn);
    canvasRoot.addAndMakeVisible (motionSyncBtn);

    motionRateBox.addItemList ({ "16 Bars", "8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8" }, 1);
    canvasRoot.addAndMakeVisible (motionRateBox);

    setupKnob (motionDepthXSlider, motionDepthXLbl, "DEPTH X", LiveKnobStyle::MotionMint, 360);
    setupKnob (motionDepthYSlider, motionDepthYLbl, "DEPTH Y", LiveKnobStyle::MotionMint, 360);
    setupKnob (motionStartSlider,  motionStartLbl,  "START",   LiveKnobStyle::MotionMint, 360);

    vuModeBtn.onClick = [this]
    {
        const bool next = ! vuMeter.isShowingGainReduction();
        vuMeter.setShowGainReduction (next);
        vuModeBtn.setButtonText (next ? "VU: GR" : "VU: OUT");
    };
    canvasRoot.addAndMakeVisible (vuModeBtn);

    loadIRBtn.onClick = [this] { openIRFileChooser(); };
    canvasRoot.addAndMakeVisible (loadIRBtn);

    lastIrName = audioProcessor.getLoadedIRName();
    irNameLbl.setText (lastIrName, juce::dontSendNotification);
    irNameLbl.setJustificationType (juce::Justification::centredLeft);
    irNameLbl.setColour (juce::Label::textColourId, juce::Colour (0xff9eb2c7));
    irNameLbl.setFont (juce::Font (juce::FontOptions (9.5f)));
    canvasRoot.addAndMakeVisible (irNameLbl);

    setupCombo (modeBox,       { "Reverb", "Live Stage" }, modeLbl, "MODE");
    setupCombo (chainBox,      { "EQ-Comp -> Stage / FX", "Comp-EQ -> Stage / FX", "Stage -> EQ-Comp -> FX", "Stage -> Comp-EQ -> FX", "Stage / FX -> Comp-EQ" }, chainLbl, "ROUTING");
    setupCombo (liveFxModeBox, { "Vocal Slap", "Arena Throw", "Slap + Throw" }, liveFxModeLbl, "FX MODE");
    setupCombo (liveFxToneBox, { "Tape / Warm", "PA Horn", "Bright Air" }, liveFxToneLbl, "FX TONE");
    setupCombo (sourceBox,     { "Vocals", "Drums", "Ensemble", "PA / Monitors", "Guitar Cab (Mono)", "Guitar Cab (Stereo)", "Bass Amp (Low End)", "Line / Direct", "FRFR Cab", "PA Line Array + Subs" }, sourceLbl, "STAGE SOURCE");
    setupCombo (monitorBox,    { "Altec Main", "NS-10 Nearfield", "JBL PA Wedge" }, monitorLbl, "PA / MONITOR");
    setupCombo (roomBox,       { "Venue (Club)", "Concert Hall", "Stadium" }, roomLbl, "LIVE VENUE");
    setupCombo (wallsBox,      { "Crowd Damped", "Live / Empty" }, wallsLbl, "ACOUSTICS");
    setupCombo (eqTubeBox,     { "El British 73 (Class-A)", "El Gringo NY (Tube)", "El Gringo 55 (Punch)", "El Pulcro (Clean)" }, eqTubeLbl, "CONSOLE PREAMP");
    setupCombo (chamberBox,    { "Chamber 1 (Bright)", "Chamber 3 (Classic)", "Chamber 5 (Deep)", "Chamber 8 (Dense)", "Custom WAV IR" }, chamberLbl, "ECHO CHAMBER");
    setupCombo (eqTypeBox,     { "El British 73 (Warm)", "El Gringo NY (Tube)", "El Gringo 55 (Punch)", "El Pulcro (Clean)" }, eqTypeLbl, "EQ MODEL");
    setupCombo (compBox,       { "El Rayo 76 (FET)", "Pasadena 2A (Opto)", "Mastering Tube" }, compLbl, "COMP MODEL");
    setupCombo (parRouteBox,   { "All Bus", "Stage Mics", "Chamber", "Close Mic" }, parRouteLbl, "PAR ROUTE");

    eqSlotMainBtn.onClick = [this] { setActiveEqSlot (0); };
    eqSlotMic2Btn.onClick = [this] { setActiveEqSlot (1); };
    eqSlotMic3Btn.onClick = [this] { setActiveEqSlot (2); };
    eqSlotMic4Btn.onClick = [this] { setActiveEqSlot (3); };
    canvasRoot.addAndMakeVisible (eqSlotMainBtn);
    canvasRoot.addAndMakeVisible (eqSlotMic2Btn);
    canvasRoot.addAndMakeVisible (eqSlotMic3Btn);
    canvasRoot.addAndMakeVisible (eqSlotMic4Btn);

    eqSlotInfoLbl.setJustificationType (juce::Justification::centredRight);
    eqSlotInfoLbl.setFont (juce::Font (juce::FontOptions (8.7f).withStyle ("Bold")));
    canvasRoot.addAndMakeVisible (eqSlotInfoLbl);

    eqOnBtn.onClick = [this]
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("On", eqOnBtn.getToggleState() ? 1.0f : 0.0f);
    };
    eqTypeBox.onChange = [this]
    {
        const int mIdx = std::clamp (eqTypeBox.getSelectedItemIndex(), 0, 3);
        updateEqFreqLabelsForModel (mIdx);
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("Type", static_cast<float> (mIdx));
    };

    eqHpfKnob.onUserValueChanged = [this] (float hz)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("Hpf", hz);
    };
    eqLowDualKnob.onUserGainChanged = [this] (float db)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("Low", db);
    };
    eqLowDualKnob.onUserFreqChanged = [this] (int idx)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("LowFreq", static_cast<float> (idx));
    };
    eqMidDualKnob.onUserGainChanged = [this] (float db)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("Mid", db);
    };
    eqMidDualKnob.onUserFreqChanged = [this] (int idx)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("MidFreq", static_cast<float> (idx));
    };
    eqHighDualKnob.onUserGainChanged = [this] (float db)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("High", db);
    };
    eqHighDualKnob.onUserFreqChanged = [this] (int idx)
    {
        if (! isSwitchingEqSlot && ! isApplyingPreset)
            mirrorEqParamIfLinked ("HighFreq", static_cast<float> (idx));
    };

    canvasRoot.addAndMakeVisible (eqHpfKnob);
    canvasRoot.addAndMakeVisible (eqLowDualKnob);
    canvasRoot.addAndMakeVisible (eqMidDualKnob);
    canvasRoot.addAndMakeVisible (eqHighDualKnob);

    setupKnob (liveFxTimeSlider, liveFxTimeLbl, "SLAP (ms)", LiveKnobStyle::MotionMint, 360);
    setupKnob (liveFxMixSlider,  liveFxMixLbl,  "FX BLEND",  LiveKnobStyle::MotionMint, 360);
    setupKnob (inGainSlider,     inGainLbl,     "INPUT",     LiveKnobStyle::MotionMint, 360);
    setupKnob (driveSlider,      driveLbl,      "DRIVE",     LiveKnobStyle::MotionMint, 360);

    setupStandKnob (mic1GainSlider, mic1SelBtn, "1: CLOSE",  0);
    setupStandKnob (mic2GainSlider, mic2SelBtn, "2: FOH",    1);
    setupStandKnob (mic3GainSlider, mic3SelBtn, "3: SHOT L", 2);
    setupStandKnob (mic4GainSlider, mic4SelBtn, "4: SHOT R", 3);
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

    setupKnob (pairWidthSlider,   pairWidthLbl,   "FOH WIDE",     LiveKnobStyle::BrushedSteel, 350);
    setupKnob (stageAttackSlider, stageAttackLbl, "STAGE ATTACK", LiveKnobStyle::BrushedSteel, 350);
    setupKnob (airTailSlider,     airTailLbl,     "AIR / TAIL",   LiveKnobStyle::BrushedSteel, 350);

    // Zona Echo Chambers: azul-acero anodizado con peso analogo firme (360 px)
    setupKnob (chMixSlider,      chMixLbl,      "SEND",      LiveKnobStyle::ChamberCyan, 360);
    setupKnob (chDecaySlider,    chDecayLbl,    "DECAY",     LiveKnobStyle::ChamberCyan, 360);
    setupKnob (chPreSlider,      chPreLbl,      "PRE-DELAY", LiveKnobStyle::ChamberCyan, 360);
    setupKnob (chWidthSlider,    chWidthLbl,    "WIDTH",     LiveKnobStyle::ChamberCyan, 360);

    // Zona Compresor: grafito oscuro mate con peso quirurgico (400 px)
    setupKnob (compThreshSlider, compThreshLbl, "THRESHOLD", LiveKnobStyle::CompGraphite, 400);
    setupKnob (compMixSlider,    compMixLbl,    "MIX",       LiveKnobStyle::CompGraphite, 400);
    setupKnob (parAmtSlider,     parAmtLbl,     "PAR BLEND", LiveKnobStyle::CompGraphite, 380);
    setupKnob (outGainSlider,    outGainLbl,    "OUTPUT",    LiveKnobStyle::BrushedSteel, 360);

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

    motionOnAtt     = std::make_unique<ButtonAtt> (v, "motionOn", motionOnBtn);
    motionMic1Att   = std::make_unique<ButtonAtt> (v, "motionMic1", motionMic1Btn);
    motionMic2Att   = std::make_unique<ButtonAtt> (v, "motionMic2", motionMic2Btn);
    motionMic3Att   = std::make_unique<ButtonAtt> (v, "motionMic3", motionMic3Btn);
    motionMic4Att   = std::make_unique<ButtonAtt> (v, "motionMic4", motionMic4Btn);
    motionRevAtt    = std::make_unique<ButtonAtt> (v, "motionRev", motionRevBtn);
    motionRetrigAtt = std::make_unique<ButtonAtt> (v, "motionRetrig", motionRetrigBtn);
    motionSyncAtt   = std::make_unique<ButtonAtt> (v, "motionSync", motionSyncBtn);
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
    compAtt       = std::make_unique<ComboAtt> (v, "compType", compBox);
    parRouteAtt   = std::make_unique<ComboAtt> (v, "parCompRoute", parRouteBox);
    motionRateAtt = std::make_unique<ComboAtt> (v, "motionRate", motionRateBox);

    sourceBox.onUserPopupOpened = [this]
    {
        sourcePopupWasActive = true;
        sourceGraceTicks = 4;
    };

    sourceBox.onChange = [this]
    {
        const int srcIdx = sourceBox.getSelectedItemIndex();
        updateMonitorBoxForSource (srcIdx);

        if (! isApplyingPreset && (sourceBox.isPopupActive() || sourcePopupWasActive))
        {
            sourcePopupWasActive = false;
            sourceGraceTicks = 0;
            // En Line/Direct (7) y FRFR Cab (8) el usuario elige libremente CLOSE STEREO; en PA Line Array (9) activa Stereo!
            if (srcIdx < 7)
            {
                const bool isMonoSource = (srcIdx == 0 || srcIdx == 4 || srcIdx == 6);
                if (auto* pMainSt = audioProcessor.apvts.getParameter ("mainStereo"))
                {
                    pMainSt->beginChangeGesture();
                    pMainSt->setValueNotifyingHost (isMonoSource ? 0.0f : 1.0f);
                    pMainSt->endChangeGesture();
                }
            }
            else if (srcIdx == 9)
            {
                if (auto* pMainSt = audioProcessor.apvts.getParameter ("mainStereo"))
                {
                    pMainSt->beginChangeGesture();
                    pMainSt->setValueNotifyingHost (1.0f);
                    pMainSt->endChangeGesture();
                }
            }
        }
        roomPad.invalidateStage();
    };

    liveFxTimeAtt = std::make_unique<SliderAtt> (v, "liveFxTime", liveFxTimeSlider);
    liveFxTimeSlider.textFromValueFunction = [] (double val) { return juce::String (static_cast<int> (std::round (val))) + " ms"; };
    liveFxTimeSlider.updateText();

    liveFxMixAtt   = std::make_unique<SliderAtt> (v, "liveFxMix", liveFxMixSlider);
    inGainAtt      = std::make_unique<SliderAtt> (v, "inputGain", inGainSlider);
    driveAtt       = std::make_unique<SliderAtt> (v, "consoleDrive", driveSlider);
    mic1GainAtt    = std::make_unique<SliderAtt> (v, "mic1Gain", mic1GainSlider);
    mic2GainAtt    = std::make_unique<SliderAtt> (v, "mic2Gain", mic2GainSlider);
    mic3GainAtt    = std::make_unique<SliderAtt> (v, "mic3Gain", mic3GainSlider);
    mic4GainAtt    = std::make_unique<SliderAtt> (v, "mic4Gain", mic4GainSlider);
    pairWidthAtt   = std::make_unique<SliderAtt> (v, "pairSpread", pairWidthSlider);
    stageAttackAtt = std::make_unique<SliderAtt> (v, "roomAttack", stageAttackSlider);
    airTailAtt     = std::make_unique<SliderAtt> (v, "roomAirTail", airTailSlider);
    chMixAtt       = std::make_unique<SliderAtt> (v, "chamberMix", chMixSlider);
    chDecayAtt     = std::make_unique<SliderAtt> (v, "chamberDecay", chDecaySlider);
    chPreAtt       = std::make_unique<SliderAtt> (v, "chamberPreDelay", chPreSlider);
    chWidthAtt     = std::make_unique<SliderAtt> (v, "chamberWidth", chWidthSlider);
    compThreshAtt  = std::make_unique<SliderAtt> (v, "compThresh", compThreshSlider);
    compMixAtt     = std::make_unique<SliderAtt> (v, "compMix", compMixSlider);
    parAmtAtt      = std::make_unique<SliderAtt> (v, "parCompAmt", parAmtSlider);
    outGainAtt     = std::make_unique<SliderAtt> (v, "outputGain", outGainSlider);
    motionDepthXAtt = std::make_unique<SliderAtt> (v, "motionDepthX", motionDepthXSlider);
    motionDepthYAtt = std::make_unique<SliderAtt> (v, "motionDepthY", motionDepthYSlider);
    motionStartAtt  = std::make_unique<SliderAtt> (v, "motionStart",  motionStartSlider);
    motionStartSlider.textFromValueFunction = [] (double val) { return juce::String (static_cast<int> (std::round (val))) + juce::String::fromUTF8 ("\xC2\xB0"); };
    motionStartSlider.updateText();

    updateSoloButtonsUI();
    setActiveEqSlot (0);
    updateMonitorBoxForSource  (pSource != nullptr ? static_cast<int> (pSource->load (std::memory_order_relaxed)) : 0);
    updateMotionRateLabels     (pMotionSync == nullptr || pMotionSync->load (std::memory_order_relaxed) >= 0.5f);
    updateMotionModeUI         (pMotionMode   != nullptr ? static_cast<int> (pMotionMode->load (std::memory_order_relaxed))   : 0);
    updateMotionMirrorUI       (pMotionMirror != nullptr ? static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)) : 1);
    updateModeVisuals          (pMode != nullptr ? static_cast<int> (pMode->load (std::memory_order_relaxed)) : 1);
    setRightPanelTab           ((pMotionOn != nullptr && pMotionOn->load (std::memory_order_relaxed) >= 0.5f) ? 1 : 0);
    updateChamberDecayFormatting (pChamberType != nullptr ? static_cast<int> (pChamberType->load (std::memory_order_relaxed)) : 1);
    updateAbButtonsUI();
    updateViewModeButtonsUI();
    updateRackStageStatusUI();
    lastStateRevision = audioProcessor.getStateRevision();
    layoutControls();

    const float savedScale = std::clamp (static_cast<float> (audioProcessor.apvts.state.getProperty ("uiScale", 1.0)), 0.75f, 1.35f);
    lastSavedUiScale = savedScale;
    pendingUiScale   = savedScale;
    setResizable (true, true);
    setResizeLimits (945, 593, 1701, 1066);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (1260.0 / 790.0);
    setSize (static_cast<int> (std::round (1260.0f * savedScale)),
             static_cast<int> (std::round (790.0f * savedScale)));

    startTimerHz (12);
}

ShangriLiveStudioEditor::~ShangriLiveStudioEditor()
{
    endLinkedShotgunGesture();
    canvasRoot.removeAllChildren();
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

void ShangriLiveStudioEditor::syncUiPrefsFromState()
{
    const auto rev = audioProcessor.getStateRevision();
    if (rev == lastStateRevision)
        return;
    lastStateRevision = rev;

    const bool savedSnap = static_cast<bool> (audioProcessor.apvts.state.getProperty ("snapCenter", true));
    snapCenterBtn.setToggleState (savedSnap, juce::dontSendNotification);
    roomPad.setSnapToCenter (savedSnap);

    const bool savedLink = static_cast<bool> (audioProcessor.apvts.state.getProperty ("link34", true));
    link34Btn.setToggleState (savedLink, juce::dontSendNotification);
    roomPad.setLinkShotguns (savedLink);
    updateEqSlotHeaderUI();

    const bool savedMono = static_cast<bool> (audioProcessor.apvts.state.getProperty ("monoCheck", false));
    monoCheckBtn.setToggleState (savedMono, juce::dontSendNotification);
    audioProcessor.setMonoCheck (savedMono);

    const bool savedIoLock = static_cast<bool> (audioProcessor.apvts.state.getProperty ("ioLock", false));
    ioLockBtn.setToggleState (savedIoLock, juce::dontSendNotification);

    const juce::String savedPresetPath = audioProcessor.apvts.state.getProperty ("currentPresetPath").toString();
    const int savedPreset = static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0));
    syncPresetBoxSelectionOnly (savedPresetPath, savedPreset);
    updateAbButtonsUI();
    motionPad.repaint();
}

void ShangriLiveStudioEditor::timerCallback()
{
    if (! isShowing())
        return;

    if (viewSwitchGraceTicks > 0)
    {
        if (--viewSwitchGraceTicks == 0)
            resized();
    }

    if (uiScaleDirty && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        uiScaleDirty = false;
        if (std::abs (pendingUiScale - lastSavedUiScale) > 0.005f)
        {
            lastSavedUiScale = pendingUiScale;
            audioProcessor.apvts.state.setProperty ("uiScale", static_cast<double> (pendingUiScale), nullptr);
        }
    }

    syncUiPrefsFromState();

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

    const auto eqSlotU = static_cast<size_t> (std::clamp (activeEqSlot, 0, 3));
    const int eqM = pEqSlotType[eqSlotU] != nullptr ? static_cast<int> (pEqSlotType[eqSlotU]->load (std::memory_order_relaxed)) : 0;
    if (eqM != lastEqModelIdx)
        updateEqFreqLabelsForModel (eqM);

    eqSlotMainBtn.setModuleActive (pEqSlotOn[0] != nullptr && pEqSlotOn[0]->load (std::memory_order_relaxed) >= 0.5f);
    eqSlotMic2Btn.setModuleActive (pEqSlotOn[1] != nullptr && pEqSlotOn[1]->load (std::memory_order_relaxed) >= 0.5f);
    eqSlotMic3Btn.setModuleActive (pEqSlotOn[2] != nullptr && pEqSlotOn[2]->load (std::memory_order_relaxed) >= 0.5f);
    eqSlotMic4Btn.setModuleActive (pEqSlotOn[3] != nullptr && pEqSlotOn[3]->load (std::memory_order_relaxed) >= 0.5f);

    const int srcNow = pSource != nullptr ? static_cast<int> (pSource->load (std::memory_order_relaxed)) : 0;
    if (srcNow != lastSourceForMonIdx)
        updateMonitorBoxForSource (srcNow);

    const bool rmOnNow  = (pRoomOn == nullptr) || (pRoomOn->load (std::memory_order_relaxed) >= 0.5f);
    const int  rmIdxNow = pRoom != nullptr ? static_cast<int> (pRoom->load (std::memory_order_relaxed)) : 0;
    if (rmOnNow != lastRoomOnUi || rmIdxNow != lastRoomIdxUi)
        updateRackStageStatusUI();

    const bool syncNow = (pMotionSync == nullptr) || (pMotionSync->load (std::memory_order_relaxed) >= 0.5f);
    if (syncNow != lastMotionSyncState)
        updateMotionRateLabels (syncNow);

    const int mModeNow = pMotionMode != nullptr ? static_cast<int> (pMotionMode->load (std::memory_order_relaxed)) : 0;
    if (mModeNow != lastMotionModeIdx)
        updateMotionModeUI (mModeNow);

    const int mMirNow = pMotionMirror != nullptr ? static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)) : 1;
    if (mMirNow != lastMotionMirrorIdx)
        updateMotionMirrorUI (mMirNow);

    chambersTabBtn.setModuleActive (pChamberOn != nullptr && pChamberOn->load (std::memory_order_relaxed) >= 0.5f);
    motionTabBtn.setModuleActive   (pMotionOn  != nullptr && pMotionOn->load  (std::memory_order_relaxed) >= 0.5f);

    const int chNow = pChamberType != nullptr ? static_cast<int> (pChamberType->load (std::memory_order_relaxed)) : 1;
    if (chNow != lastChamberTypeIdx)
        updateChamberDecayFormatting (chNow);

    if (audioProcessor.getActiveAbSlot() != lastAbSlotUi)
        updateAbButtonsUI();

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

void ShangriLiveStudioEditor::updateEqFreqLabelsForModel (int eqModelIdx)
{
    lastEqModelIdx = std::clamp (eqModelIdx, 0, 3);
    switch (lastEqModelIdx)
    {
        case 0: // Neve 1073
            eqLowDualKnob.setFreqLabels  ({ "35", "60", "110", "220", "300" });
            eqMidDualKnob.setFreqLabels  ({ "360", "700", "1.6k", "3.2k", "4.8k" });
            eqHighDualKnob.setFreqLabels ({ "8k", "10k", "12k", "16k", "20k" });
            break;
        case 1: // Pultec EQP-1A
            eqLowDualKnob.setFreqLabels  ({ "20", "30", "60", "100", "160" });
            eqMidDualKnob.setFreqLabels  ({ "200", "300", "500", "700", "1.5k" });
            eqHighDualKnob.setFreqLabels ({ "3k", "5k", "8k", "12k", "16k" });
            break;
        case 2: // API 550A
            eqLowDualKnob.setFreqLabels  ({ "50", "100", "200", "300", "400" });
            eqMidDualKnob.setFreqLabels  ({ "400", "800", "1.5k", "3k", "5k" });
            eqHighDualKnob.setFreqLabels ({ "5k", "7k", "10k", "12.5k", "15k" });
            break;
        default: // 3: SSL 4000E
            eqLowDualKnob.setFreqLabels  ({ "40", "80", "140", "240", "400" });
            eqMidDualKnob.setFreqLabels  ({ "350", "800", "1.8k", "3.5k", "6k" });
            eqHighDualKnob.setFreqLabels ({ "6k", "9k", "12k", "15k", "18k" });
            break;
    }
}

void ShangriLiveStudioEditor::setActiveEqSlot (int slotIdx)
{
    activeEqSlot = std::clamp (slotIdx, 0, 3);
    const juce::ScopedValueSetter<bool> switchGuard (isSwitchingEqSlot, true);

    auto& v = audioProcessor.apvts;
    const juce::String pfx = (activeEqSlot == 0) ? "eq" : ("eqMic" + juce::String (activeEqSlot + 1));

    eqOnAtt.reset();
    eqTypeAtt.reset();
    eqOnAtt   = std::make_unique<ButtonAtt> (v, pfx + "On",   eqOnBtn);
    eqTypeAtt = std::make_unique<ComboAtt>  (v, pfx + "Type", eqTypeBox);

    eqHpfKnob.rebindParameter      (v, pfx + "Hpf");
    eqLowDualKnob.rebindParameters (v, pfx + "Low",  pfx + "LowFreq");
    eqMidDualKnob.rebindParameters (v, pfx + "Mid",  pfx + "MidFreq");
    eqHighDualKnob.rebindParameters(v, pfx + "High", pfx + "HighFreq");

    const auto u = static_cast<size_t> (activeEqSlot);
    const int eqM = pEqSlotType[u] != nullptr ? static_cast<int> (pEqSlotType[u]->load (std::memory_order_relaxed)) : 0;
    lastEqModelIdx = -1;
    updateEqFreqLabelsForModel (eqM);
    updateEqSlotHeaderUI();
}

void ShangriLiveStudioEditor::updateEqSlotHeaderUI()
{
    const bool linked34 = link34Btn.getToggleState() && (activeEqSlot == 2 || activeEqSlot == 3);
    eqSlotMainBtn.setSelected (activeEqSlot == 0);
    eqSlotMic2Btn.setSelected (activeEqSlot == 1);
    eqSlotMic3Btn.setSelected (activeEqSlot == 2 || linked34);
    eqSlotMic4Btn.setSelected (activeEqSlot == 3 || linked34);

    if (activeEqSlot == 0)
    {
        eqSlotInfoLbl.setText ("MAIN CONSOLE  |  2x HQ", juce::dontSendNotification);
        eqSlotInfoLbl.setColour (juce::Label::textColourId, juce::Colour (0xff7fd4ff));
    }
    else if (activeEqSlot == 1)
    {
        eqSlotInfoLbl.setText ("MIC 2: FOH PAIR  |  1x EQ", juce::dontSendNotification);
        eqSlotInfoLbl.setColour (juce::Label::textColourId, juce::Colour (0xfff2a65a));
    }
    else if (linked34)
    {
        eqSlotInfoLbl.setText ("MIC 3+4 SHOTGUNS  |  LINKED 1x", juce::dontSendNotification);
        eqSlotInfoLbl.setColour (juce::Label::textColourId, juce::Colour (0xff4ee0b8));
    }
    else if (activeEqSlot == 2)
    {
        eqSlotInfoLbl.setText ("MIC 3: SHOTGUN L  |  1x EQ", juce::dontSendNotification);
        eqSlotInfoLbl.setColour (juce::Label::textColourId, juce::Colour (0xff4ee0b8));
    }
    else
    {
        eqSlotInfoLbl.setText ("MIC 4: SHOTGUN R  |  1x EQ", juce::dontSendNotification);
        eqSlotInfoLbl.setColour (juce::Label::textColourId, juce::Colour (0xffdbe8f5));
    }
}

void ShangriLiveStudioEditor::mirrorEqParamIfLinked (const juce::String& paramSuffix, float plainVal)
{
    if (! link34Btn.getToggleState() || (activeEqSlot != 2 && activeEqSlot != 3))
        return;

    const int partnerMic = (activeEqSlot == 2) ? 4 : 3;
    const juce::String dstId = "eqMic" + juce::String (partnerMic) + paramSuffix;
    if (auto* pDst = audioProcessor.apvts.getParameter (dstId))
    {
        pDst->beginChangeGesture();
        pDst->setValueNotifyingHost (pDst->convertTo0to1 (plainVal));
        pDst->endChangeGesture();
    }
}

void ShangriLiveStudioEditor::updateMonitorBoxForSource (int sourceIdx)
{
    lastSourceForMonIdx = sourceIdx;
    const bool isFrfr = (sourceIdx == 8);
    monitorLbl.setText (isFrfr ? "FRFR CABINET" : "PA / MONITOR", juce::dontSendNotification);
    if (isFrfr)
    {
        monitorBox.changeItemText (1, "FRFR Guitar (12\")");
        monitorBox.changeItemText (2, "FRFR Bass (15\")");
        monitorBox.changeItemText (3, "FRFR Studio (Flat)");
    }
    else
    {
        monitorBox.changeItemText (1, "Altec Main");
        monitorBox.changeItemText (2, "NS-10 Nearfield");
        monitorBox.changeItemText (3, "JBL PA Wedge");
    }
    monitorBox.repaint();
}

void ShangriLiveStudioEditor::updateMotionRateLabels (bool syncOn)
{
    lastMotionSyncState = syncOn;
    static constexpr std::array<const char*, 8> syncLbls { "16 Bars", "8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8" };
    static constexpr std::array<const char*, 8> freeLbls { "0.06 Hz", "0.12 Hz", "0.24 Hz", "0.45 Hz", "0.85 Hz", "1.50 Hz", "2.60 Hz", "4.20 Hz" };
    for (int i = 0; i < 8; ++i)
        motionRateBox.changeItemText (i + 1, syncOn ? syncLbls[static_cast<size_t> (i)] : freeLbls[static_cast<size_t> (i)]);
    motionRateBox.repaint();
}

void ShangriLiveStudioEditor::updateMotionModeUI (int modeIdx)
{
    lastMotionModeIdx = std::clamp (modeIdx, 0, 1);
    motionModeBtn.setButtonText (lastMotionModeIdx == 1 ? "STAGE" : "LOCAL");
    motionModeBtn.setToggleState (lastMotionModeIdx == 1, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::updateMotionMirrorUI (int mirrorIdx)
{
    lastMotionMirrorIdx = std::clamp (mirrorIdx, 0, 2);
    static constexpr std::array<const char*, 3> mirLabels { "MIR:OFF", "MIR: X", "MIR:XY" };
    motionMirrorBtn.setButtonText (mirLabels[static_cast<size_t> (lastMotionMirrorIdx)]);
    motionMirrorBtn.setToggleState (lastMotionMirrorIdx > 0, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::setRightPanelTab (int tabIdx)
{
    rightPanelTab = std::clamp (tabIdx, 0, 1);
    chambersTabBtn.setSelected (rightPanelTab == 0);
    motionTabBtn.setSelected   (rightPanelTab == 1);
    layoutControls();
    canvasRoot.repaint();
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
    audioProcessor.beginUndoTransaction ("Factory Preset");

    const bool keepIo = ioLockBtn.getToggleState();
    const float keptIn  = audioProcessor.apvts.getRawParameterValue ("inputGain")  != nullptr ? audioProcessor.apvts.getRawParameterValue ("inputGain")->load (std::memory_order_relaxed)  : 0.0f;
    const float keptOut = audioProcessor.apvts.getRawParameterValue ("outputGain") != nullptr ? audioProcessor.apvts.getRawParameterValue ("outputGain")->load (std::memory_order_relaxed) : 0.0f;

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

    // Clean baseline defaults
    setParam ("liveFxOn", 0.0f);
    setParam ("liveFxMode", 2.0f);
    setParam ("liveFxTone", 1.0f);
    setParam ("liveFxTime", 92.0f);
    setParam ("liveFxMix", 0.30f);
    setParam ("roomOn", 1.0f);
    setParam ("roomDeMud", 0.0f);
    setParam ("roomAttack", 0.0f);
    setParam ("motionOn", 0.0f);
    setParam ("motionMode", 0.0f);
    setParam ("motionShape", 5.0f);
    setParam ("motionMic1", 0.0f);
    setParam ("motionMic2", 1.0f);
    setParam ("motionMic3", 1.0f);
    setParam ("motionMic4", 1.0f);
    setParam ("motionMirror", 1.0f);
    setParam ("motionRev", 0.0f);
    setParam ("motionRetrig", 1.0f);
    setParam ("motionSync", 1.0f);
    setParam ("motionRate", 4.0f);
    setParam ("motionDepthX", 0.65f);
    setParam ("motionDepthY", 0.55f);
    setParam ("motionStart", 0.0f);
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
    setParam ("eqType", 0.0f);
    setParam ("eqTubeModel", 0.0f);
    setParam ("consoleDrive", 0.16f);
    setParam ("eqHpf", 20.0f);
    setParam ("eqLowFreq", 2.0f);  setParam ("eqLow", 0.0f);
    setParam ("eqMidFreq", 2.0f);  setParam ("eqMid", 0.0f);
    setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 0.0f);
    for (int m = 2; m <= 4; ++m)
    {
        const juce::String pfx = "eqMic" + juce::String (m);
        setParam (pfx + "On", 0.0f);
        setParam (pfx + "Type", 0.0f);
        setParam (pfx + "Hpf", 20.0f);
        setParam (pfx + "LowFreq", 2.0f);  setParam (pfx + "Low", 0.0f);
        setParam (pfx + "MidFreq", 2.0f);  setParam (pfx + "Mid", 0.0f);
        setParam (pfx + "HighFreq", 2.0f); setParam (pfx + "High", 0.0f);
    }
    setParam ("compOn", 1.0f);
    setParam ("compType", 1.0f);
    setParam ("compThresh", -16.0f);
    setParam ("compMix", 1.0f);
    setParam ("compScLink", 1.0f);
    setParam ("compScFilter", 0.0f);
    setParam ("inputGain",  keepIo ? keptIn  : 0.0f);
    setParam ("outputGain", keepIo ? keptOut : 0.0f);

    bool showMotionTab = false;

    switch (idx)
    {
        // =====================================================================
        // 00. DEFAULT — BLANK CANVAS (Stage ON: 1:CLOSE + Shotguns sutiles, EQ & Comp ON en 0 dB)
        // =====================================================================
        case 0: // 00. Default - Blank Canvas
            setParam ("source", 0.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f);
            setMics (0.0f, 0.16f, 1.00f, -0.28f, 0.52f, 0.00f, -0.58f, 0.80f, 0.18f, 0.58f, 0.80f, 0.18f);
            setParam ("liveFxOn", 0.0f); setParam ("chamberOn", 0.0f); setParam ("motionOn", 0.0f);
            setParam ("eqOn", 1.0f); setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.0f);
            setParam ("compOn", 1.0f); setParam ("compType", 0.0f); setParam ("compThresh", 0.0f); setParam ("compMix", 1.0f);
            break;

        // =====================================================================
        // A. VOCALS FOH & CONCERT FX (01..08)
        // =====================================================================
        case 1: // 01. Vocal - Stadium Rock Lead (Slap + Throw)
            setParam ("source", 0.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.22f); setParam ("roomAirTail", 0.36f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 2.0f); setParam ("liveFxTone", 1.0f); setParam ("liveFxTime", 95.0f); setParam ("liveFxMix", 0.32f);
            setMics (0.0f, 0.14f, 1.0f, 0.0f, 0.50f, 0.24f, -0.68f, 0.80f, 0.18f, 0.68f, 0.80f, 0.18f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.18f);
            setParam ("eqHpf", 95.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 0.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.85f); setParam ("compScFilter", 1.0f);
            break;

        case 2: // 02. Vocal - Club Intimate Lead (Tape Slap)
            setParam ("source", 0.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.32f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 0.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 82.0f); setParam ("liveFxMix", 0.24f);
            setMics (0.0f, 0.12f, 1.02f, -0.20f, 0.46f, 0.20f, -0.52f, 0.74f, 0.10f, 0.52f, 0.74f, 0.10f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.15f);
            setParam ("eqHpf", 90.0f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", -2.0f); setParam ("eqHighFreq", 3.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 1.0f); setParam ("compThresh", -17.0f); setParam ("compMix", 0.90f); setParam ("compScFilter", 1.0f);
            break;

        case 3: // 03. Vocal - Concert Hall Epic Arena
            setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.30f); setParam ("roomAirTail", 0.40f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 1.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 108.0f); setParam ("liveFxMix", 0.30f);
            setMics (0.0f, 0.16f, 0.96f, 0.0f, 0.54f, 0.30f, -0.72f, 0.82f, 0.24f, 0.72f, 0.82f, 0.24f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.14f); setParam ("chamberPreDelay", 28.0f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.14f);
            setParam ("eqHpf", 85.0f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 4.0f); setParam ("eqHigh", 1.5f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.90f); setParam ("compScFilter", 1.0f);
            break;

        case 4: // 04. Vocal - Arena Ballad (Long Throw + Bloom)
            setParam ("source", 0.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.58f); setParam ("pairSpread", 1.30f); setParam ("roomAirTail", 0.62f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 1.0f); setParam ("liveFxTone", 2.0f); setParam ("liveFxTime", 132.0f); setParam ("liveFxMix", 0.34f);
            setMics (0.0f, 0.16f, 0.94f, 0.0f, 0.58f, 0.36f, -0.82f, 0.84f, 0.34f, 0.82f, 0.84f, 0.34f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 2.0f); setParam ("chamberMix", 0.22f); setParam ("chamberDecay", 0.84f); setParam ("chamberPreDelay", 38.0f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.12f);
            setParam ("eqHpf", 90.0f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", -2.0f); setParam ("eqHighFreq", 4.0f); setParam ("eqHigh", 2.0f);
            setParam ("compType", 1.0f); setParam ("compThresh", -17.5f); setParam ("compScFilter", 1.0f);
            break;

        case 5: // 05. Vocal - Close Mic NY Crush (Upfront FOH)
            setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.42f); setParam ("roomAirTail", 0.44f);
            setMics (0.0f, 0.12f, 1.02f, 0.0f, 0.52f, 0.30f, -0.70f, 0.80f, 0.22f, 0.70f, 0.80f, 0.22f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.24f);
            setParam ("eqHpf", 95.0f); setParam ("eqMidFreq", 3.0f); setParam ("eqMid", 1.8f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.8f);
            setParam ("compType", 1.0f); setParam ("compThresh", -17.0f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 3.0f); setParam ("parCompAmt", 0.36f);
            break;

        case 6: // 06. Vocal - Backing Choir 360 Hall Spread
            showMotionTab = true;
            setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.34f); setParam ("pairSpread", 1.38f); setParam ("roomAirTail", 0.56f);
            setMics (0.0f, 0.30f, 0.78f, 0.0f, 0.58f, 0.48f, -0.76f, 0.80f, 0.40f, 0.76f, 0.80f, 0.40f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 5.0f); // STAGE Arch (dry ctr / deep sides)
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 1.0f); setParam ("motionRate", 1.0f); setParam ("motionDepthX", 0.42f); setParam ("motionDepthY", 0.30f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.24f); setParam ("chamberWidth", 1.32f);
            setParam ("eqType", 3.0f); setParam ("eqHpf", 150.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -2.4f); setParam ("eqHighFreq", 3.0f); setParam ("eqHigh", 2.0f);
            setParam ("compType", 1.0f); setParam ("compThresh", -19.0f); setParam ("compScFilter", 1.0f);
            break;

        case 7: // 07. Vocal - Tight Club Haas Doubler (L/R)
            setParam ("chainOrder", 1.0f); setParam ("source", 0.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.34f);
            setMics (0.0f, 0.10f, 1.00f, 0.0f, 0.45f, 0.0f, -0.76f, 0.34f, 0.44f, 0.76f, 0.48f, 0.44f);
            setParam ("eqType", 3.0f); setParam ("eqTubeModel", 3.0f); setParam ("consoleDrive", 0.0f);
            setParam ("eqHpf", 95.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.70f); setParam ("compScFilter", 1.0f);
            break;

        case 8: // 08. Vocal - Pure Parallel Slap & Throw (No Stage)
            setParam ("roomOn", 0.0f); setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 2.0f); setParam ("liveFxTone", 1.0f); setParam ("liveFxTime", 96.0f); setParam ("liveFxMix", 0.38f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.14f);
            setParam ("eqHpf", 85.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.6f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.5f); setParam ("compScFilter", 1.0f);
            break;

        // =====================================================================
        // B. SYNTHS, PADS, KEYS & 360° MOTION EXPERIMENTS (09..18)
        // =====================================================================
        case 9: // 09. 360 Microshift - F-B Linear Push-Pull (MIR:XY, constant-speed +-8 cents Doppler!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 0.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.38f);
            setMics (0.0f, 0.12f, 1.00f, 0.0f, 0.46f, 0.0f, -0.78f, 0.50f, 0.48f, 0.78f, 0.50f, 0.48f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 0.0f); setParam ("motionShape", 0.0f); // 01 F-B LINEAR
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 0.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 2.0f); setParam ("motionRate", 4.0f); setParam ("motionDepthX", 0.0f); setParam ("motionDepthY", 0.18f);
            setParam ("eqType", 0.0f); setParam ("eqHpf", 85.0f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.2f);
            break;

        case 10: // 10. 360 Breath - F-B Smooth Groove (Start 0 deg: tight on Beat 1 -> blooms back on offbeat!)
            showMotionTab = true;
            setParam ("source", 2.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("pairSpread", 1.24f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.14f, 1.00f, 0.0f, 0.50f, 0.46f, -0.68f, 0.80f, 0.28f, 0.68f, 0.80f, 0.28f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 1.0f); // 02 F-B SMOOTH
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 1.0f); setParam ("motionRate", 4.0f); setParam ("motionDepthX", 0.0f); setParam ("motionDepthY", 0.90f); setParam ("motionStart", 0.0f);
            break;

        case 11: // 11. 360 Pan - L-R Beat Ping-Pong (Start 270 deg: hard Left on Beat 1, hard Right on Beat 3!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("phaseAlign", 1.0f);
            setMics (0.0f, 0.24f, 0.96f, 0.0f, 0.56f, 0.38f, -0.72f, 0.80f, 0.24f, 0.72f, 0.80f, 0.24f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 2.0f); // 03 L-R PAN
            setParam ("motionMic1", 1.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 0.0f); setParam ("motionMic4", 0.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 4.0f); setParam ("motionDepthX", 0.96f); setParam ("motionDepthY", 0.0f); setParam ("motionStart", 270.0f);
            break;

        case 12: // 12. 360 Cross - Diagonal Stadium X (Shot L + Shot R crossing in a giant X with MIR:X!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("roomAirTail", 0.54f);
            setMics (0.0f, 0.16f, 0.82f, 0.0f, 0.52f, 0.0f, -0.74f, 0.78f, 0.58f, 0.74f, 0.78f, 0.58f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 3.0f); // 04 DIAGONAL
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 0.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 1.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.92f); setParam ("motionDepthY", 0.90f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.16f);
            break;

        case 13: // 13. 360 Swell - Reverse Rush Ramp (85% slow advance from back of Concert Hall forward!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("roomAirTail", 0.62f);
            setMics (0.0f, 0.16f, 0.66f, 0.0f, 0.50f, 0.56f, -0.72f, 0.80f, 0.44f, 0.72f, 0.80f, 0.44f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 4.0f); // 05 SWELL RAMP
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 1.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.0f); setParam ("motionDepthY", 0.94f); setParam ("motionStart", 0.0f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.20f);
            setParam ("eqType", 1.0f); setParam ("eqHighFreq", 4.0f); setParam ("eqHigh", 1.6f);
            break;

        case 14: // 14. 360 Arch - Dry Center / Deep Sides (Stage Arch: intimate in middle, lush reverb at L/R!)
            showMotionTab = true;
            setParam ("source", 2.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("pairSpread", 1.26f); setParam ("roomAirTail", 0.58f);
            setMics (0.0f, 0.20f, 0.90f, 0.0f, 0.52f, 0.48f, -0.68f, 0.78f, 0.42f, 0.68f, 0.78f, 0.42f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 5.0f); // 06 STAGE ARCH
            setParam ("motionMic1", 1.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.90f); setParam ("motionDepthY", 0.84f);
            setParam ("eqType", 1.0f); setParam ("eqHighFreq", 4.0f); setParam ("eqHigh", 1.4f);
            break;

        case 15: // 15. 360 Pendulum - Wide Sides / Deep Center (Hall Pendulum U-Arc: clears center for vocals!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.22f, 0.88f, 0.0f, 0.50f, 0.44f, -0.74f, 0.74f, 0.36f, 0.74f, 0.74f, 0.36f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 6.0f); // 07 HALL PENDULUM
            setParam ("motionMic1", 1.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 0.0f); setParam ("motionMic4", 0.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 4.0f); setParam ("motionDepthX", 0.92f); setParam ("motionDepthY", 0.82f);
            break;

        case 16: // 16. 360 Doppler - Stadium 65m Fly-By (Circle 360, FREE DELAY real acoustic pitch sweep!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 0.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomAirTail", 0.56f);
            setMics (0.0f, 0.46f, 0.96f, 0.0f, 0.56f, 0.44f, -0.66f, 0.80f, 0.30f, 0.66f, 0.80f, 0.30f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 7.0f); // 08 CIRCLE 360
            setParam ("motionMic1", 1.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 0.0f); setParam ("motionMic4", 0.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.95f); setParam ("motionDepthY", 0.92f); setParam ("motionStart", 270.0f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.16f);
            break;

        case 17: // 17. 360 Quad - 4-Corner Arena Tour (Square perimeter: 4 distinct spatial scenes per bar!)
            showMotionTab = true;
            setParam ("source", 2.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("roomAirTail", 0.56f);
            setMics (0.0f, 0.24f, 0.86f, 0.0f, 0.56f, 0.52f, -0.66f, 0.78f, 0.42f, 0.66f, 0.78f, 0.42f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 8.0f); // 09 SQUARE
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.92f); setParam ("motionDepthY", 0.88f);
            setParam ("eqType", 1.0f); setParam ("consoleDrive", 0.24f);
            break;

        case 18: // 18. 360 Bloom - Mono-to-Wide Cinema (V-Bloom: dry stage focus opening to full rear width!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 1.0f); setParam ("roomAttack", 0.24f); setParam ("roomAirTail", 0.60f);
            setMics (0.0f, 0.20f, 0.92f, 0.0f, 0.54f, 0.50f, -0.70f, 0.80f, 0.36f, 0.70f, 0.80f, 0.36f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 9.0f); // 10 V-BLOOM
            setParam ("motionMic1", 1.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.94f); setParam ("motionDepthY", 0.90f); setParam ("motionStart", 0.0f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.18f);
            break;

        // =====================================================================
        // C. DRUMS & PERCUSSION — CLUB, HALL & STADIUM (19..25)
        // =====================================================================
        case 19: // 19. Drums - Venue Club Punch (24m)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.12f); setParam ("roomAttack", 0.26f); setParam ("roomAirTail", 0.36f);
            setMics (0.0f, 0.18f, 0.95f, 0.0f, 0.52f, 0.44f, -0.70f, 0.80f, 0.34f, 0.70f, 0.80f, 0.34f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.28f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.2f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 0.0f); setParam ("compThresh", -20.0f); setParam ("compMix", 0.85f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.40f);
            break;

        case 20: // 20. Drums - Concert Hall Big Kit (34m)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.18f); setParam ("roomAttack", 0.32f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.18f, 0.94f, 0.0f, 0.54f, 0.46f, -0.76f, 0.84f, 0.40f, 0.76f, 0.84f, 0.40f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.26f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -2.0f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 0.0f); setParam ("compThresh", -20.0f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.42f);
            break;

        case 21: // 21. Drums - Stadium Massive Arena (65m)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.22f); setParam ("roomAttack", 0.42f); setParam ("roomAirTail", 0.54f);
            setMics (0.0f, 0.18f, 0.92f, 0.0f, 0.56f, 0.46f, -0.82f, 0.88f, 0.46f, 0.82f, 0.88f, 0.46f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.26f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -2.2f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 0.0f); setParam ("compThresh", -21.0f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.46f);
            break;

        case 22: // 22. Drums - Transient-Safe Arena Bloom (Attack)
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAttack", 0.65f); setParam ("pairSpread", 1.28f); setParam ("roomAirTail", 0.56f);
            setMics (0.0f, 0.14f, 0.98f, 0.0f, 0.56f, 0.58f, -0.80f, 0.86f, 0.48f, 0.80f, 0.86f, 0.48f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.24f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 1.8f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.6f);
            setParam ("compType", 0.0f); setParam ("compThresh", -18.5f); setParam ("compMix", 0.75f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.44f);
            break;

        case 23: // 23. Drums - Close Mic NY Slam + Clean Hall
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAttack", 0.36f); setParam ("roomAirTail", 0.44f);
            setMics (0.0f, 0.16f, 0.98f, 0.0f, 0.54f, 0.40f, -0.74f, 0.82f, 0.32f, 0.74f, 0.82f, 0.32f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.30f);
            setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.2f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 0.0f); setParam ("compThresh", -18.0f); setParam ("compMix", 0.70f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 3.0f); setParam ("parCompAmt", 0.46f);
            break;

        case 24: // 24. Drums - 360 Infinity Hall Swirl (Close Fixed, Mics 2-4 weaving figure-8!)
            showMotionTab = true;
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAttack", 0.42f); setParam ("pairSpread", 1.25f); setParam ("roomAirTail", 0.55f);
            setMics (0.0f, 0.16f, 0.96f, 0.0f, 0.54f, 0.54f, -0.62f, 0.78f, 0.44f, 0.62f, 0.78f, 0.44f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 10.0f); // 11 INFINITY
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 3.0f); setParam ("motionDepthX", 0.86f); setParam ("motionDepthY", 0.78f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 1.0f); setParam ("parCompAmt", 0.42f);
            break;

        case 25: // 25. Drums - 360 Backbeat Comb Phaser (F-B Smooth, PHASE OFF + Polarity Inv, 90 deg!)
            showMotionTab = true;
            setParam ("chainOrder", 2.0f); setParam ("source", 1.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 0.0f); setParam ("phaseInvert", 1.0f); setParam ("roomAirTail", 0.36f);
            setMics (0.0f, 0.10f, 0.94f, 0.04f, 0.16f, 0.72f, -0.54f, 0.60f, 0.0f, 0.54f, 0.60f, 0.0f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 0.0f); setParam ("motionShape", 1.0f); // 02 F-B SMOOTH
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 0.0f); setParam ("motionMic4", 0.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 5.0f); setParam ("motionDepthX", 0.0f); setParam ("motionDepthY", 0.18f); setParam ("motionStart", 90.0f);
            setParam ("eqType", 2.0f); setParam ("consoleDrive", 0.28f);
            break;

        // =====================================================================
        // D. GUITARS — CABS, FRFR & NAM / PEDALBOARDS (26..32)
        // =====================================================================
        case 26: // 26. Guitar - Venue Rock Cab Live (Mono)
            setParam ("chainOrder", 2.0f); setParam ("source", 4.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.32f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 0.0f); setParam ("liveFxTone", 0.0f); setParam ("liveFxTime", 78.0f); setParam ("liveFxMix", 0.18f);
            setMics (0.06f, 0.14f, 1.02f, -0.32f, 0.48f, 0.28f, -0.58f, 0.74f, 0.16f, 0.58f, 0.74f, 0.16f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.34f);
            setParam ("eqHpf", 80.0f); setParam ("eqMidFreq", 2.0f); setParam ("eqMid", 1.6f); setParam ("eqHighFreq", 1.0f); setParam ("eqHigh", 0.8f);
            setParam ("compType", 0.0f); setParam ("compThresh", -17.5f); setParam ("compMix", 0.80f);
            break;

        case 27: // 27. Guitar - Stadium Wide Stereo Wall
            setParam ("chainOrder", 2.0f); setParam ("source", 5.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("pairSpread", 1.24f); setParam ("roomAirTail", 0.46f);
            setParam ("liveFxOn", 1.0f); setParam ("liveFxMode", 1.0f); setParam ("liveFxTone", 2.0f); setParam ("liveFxTime", 112.0f); setParam ("liveFxMix", 0.26f);
            setMics (0.0f, 0.20f, 0.94f, 0.0f, 0.54f, 0.38f, -0.80f, 0.84f, 0.36f, 0.80f, 0.84f, 0.36f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.24f);
            setParam ("eqHpf", 80.0f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", -1.8f); setParam ("eqHighFreq", 3.0f); setParam ("eqHigh", 1.2f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.5f); setParam ("compScFilter", 1.0f);
            break;

        case 28: // 28. Guitar - NAM / Pedalboard Line Direct Stadium
            setParam ("source", 7.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAttack", 0.30f); setParam ("pairSpread", 1.20f); setParam ("roomAirTail", 0.46f);
            setMics (0.0f, 0.16f, 1.00f, 0.0f, 0.50f, 0.34f, -0.74f, 0.80f, 0.24f, 0.74f, 0.80f, 0.24f);
            setParam ("eqType", 0.0f); setParam ("consoleDrive", 0.16f); setParam ("eqHpf", 75.0f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.0f); setParam ("compMix", 0.65f);
            break;

        case 29: // 29. Guitar - NAM / Modeler FRFR White 12" Club
            setParam ("chainOrder", 2.0f); setParam ("source", 8.0f); setParam ("monitorType", 0.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f);
            setParam ("mainStereo", 0.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.34f);
            setMics (0.08f, 0.14f, 1.02f, -0.26f, 0.48f, 0.30f, -0.58f, 0.76f, 0.16f, 0.58f, 0.76f, 0.16f);
            setParam ("eqType", 0.0f); setParam ("consoleDrive", 0.24f); setParam ("eqHpf", 75.0f); setParam ("eqMidFreq", 2.0f); setParam ("eqMid", 1.2f);
            setParam ("compType", 0.0f); setParam ("compThresh", -17.0f); setParam ("compMix", 0.75f);
            break;

        case 30: // 30. Guitar - Dual Stereo FRFR Rig (Concert Hall)
            setParam ("chainOrder", 2.0f); setParam ("source", 8.0f); setParam ("monitorType", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f);
            setParam ("mainStereo", 1.0f); setParam ("roomDeMud", 1.0f); setParam ("pairSpread", 1.26f); setParam ("roomAttack", 0.28f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.18f, 0.96f, 0.0f, 0.52f, 0.40f, -0.78f, 0.82f, 0.30f, 0.78f, 0.82f, 0.30f);
            setParam ("eqType", 0.0f); setParam ("consoleDrive", 0.22f); setParam ("eqHpf", 78.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.4f);
            setParam ("compType", 1.0f); setParam ("compThresh", -16.0f); setParam ("compMix", 0.70f);
            break;

        case 31: // 31. Guitar - 360 Natural Microshift (Organic Drift, MIR:XY non-cyclic human width!)
            showMotionTab = true;
            setParam ("chainOrder", 2.0f); setParam ("source", 4.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.36f);
            setMics (0.0f, 0.10f, 0.96f, 0.0f, 0.46f, 0.0f, -0.76f, 0.48f, 0.50f, 0.76f, 0.48f, 0.50f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 0.0f); setParam ("motionShape", 11.0f); // 12 ORGANIC DRIFT
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 0.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 2.0f); setParam ("motionRate", 2.0f); setParam ("motionDepthX", 0.22f); setParam ("motionDepthY", 0.18f);
            setParam ("eqType", 0.0f); setParam ("consoleDrive", 0.28f); setParam ("eqHpf", 85.0f); setParam ("eqMidFreq", 2.0f); setParam ("eqMid", 1.2f);
            break;

        case 32: // 32. Guitar - 360 Variable Haas Wall (F-B Linear: Close L fixed, Shot R sweeping linearly!)
            showMotionTab = true;
            setParam ("chainOrder", 2.0f); setParam ("source", 4.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomDeMud", 1.0f);
            setMics (-0.88f, 0.10f, 0.96f, 0.0f, 0.45f, 0.0f, -0.78f, 0.50f, 0.0f, 0.88f, 0.44f, 0.90f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 0.0f); setParam ("motionShape", 0.0f); // 01 F-B LINEAR
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 0.0f); setParam ("motionMic3", 0.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 0.0f); setParam ("motionRate", 2.0f); setParam ("motionDepthX", 0.0f); setParam ("motionDepthY", 0.48f);
            setParam ("eqType", 2.0f); setParam ("consoleDrive", 0.30f); setParam ("eqHpf", 90.0f); setParam ("eqMidFreq", 2.0f); setParam ("eqMid", 1.4f);
            break;

        // =====================================================================
        // E. BASS — LIVE RIGS, FRFR 15" & SUB PA (33..36)
        // =====================================================================
        case 33: // 33. Bass - Venue Live Amp Weight (Pultec)
            setParam ("chainOrder", 2.0f); setParam ("source", 6.0f); setParam ("room", 0.0f); setParam ("walls", 0.0f); setParam ("roomAirTail", 0.20f);
            setMics (0.0f, 0.14f, 1.04f, -0.24f, 0.46f, 0.18f, -0.48f, 0.72f, 0.0f, 0.48f, 0.72f, 0.0f);
            setParam ("eqType", 1.0f); setParam ("eqTubeModel", 1.0f); setParam ("consoleDrive", 0.30f);
            setParam ("eqHpf", 32.0f); setParam ("eqLowFreq", 2.0f); setParam ("eqLow", 2.4f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", -1.8f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.5f); setParam ("compScFilter", 1.0f);
            break;

        case 34: // 34. Bass - Modern Rig FRFR 15" Arena
            setParam ("chainOrder", 2.0f); setParam ("source", 8.0f); setParam ("monitorType", 1.0f); setParam ("room", 2.0f); setParam ("walls", 0.0f);
            setParam ("mainStereo", 0.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.26f);
            setMics (0.0f, 0.14f, 1.04f, 0.0f, 0.48f, 0.24f, -0.60f, 0.74f, 0.12f, 0.60f, 0.74f, 0.12f);
            setParam ("eqType", 2.0f); setParam ("eqTubeModel", 2.0f); setParam ("consoleDrive", 0.30f);
            setParam ("eqHpf", 30.0f); setParam ("eqLowFreq", 0.0f); setParam ("eqLow", 2.0f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", 1.6f);
            setParam ("compType", 0.0f); setParam ("compThresh", -19.0f); setParam ("compScFilter", 1.0f);
            break;

        case 35: // 35. Bass - Stadium Sub Anchor + Close Crush
            setParam ("chainOrder", 2.0f); setParam ("source", 6.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f);
            setParam ("roomAirTail", 0.26f);
            setMics (0.0f, 0.12f, 1.04f, 0.0f, 0.48f, 0.28f, -0.66f, 0.76f, 0.16f, 0.66f, 0.76f, 0.16f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.34f);
            setParam ("eqHpf", 32.0f); setParam ("eqLowFreq", 1.0f); setParam ("eqLow", 2.2f); setParam ("eqMidFreq", 1.0f); setParam ("eqMid", 1.4f);
            setParam ("compType", 1.0f); setParam ("compThresh", -18.0f); setParam ("compScFilter", 1.0f);
            setParam ("parCompOn", 1.0f); setParam ("parCompRoute", 3.0f); setParam ("parCompAmt", 0.34f);
            break;

        case 36: // 36. Synth / Keys - 360 Organic Drift Space (Stadium 65m, non-cyclic wide motion!)
            showMotionTab = true;
            setParam ("source", 7.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("phaseAlign", 0.0f); setParam ("roomAttack", 0.32f); setParam ("roomAirTail", 0.62f);
            setMics (0.0f, 0.26f, 0.84f, 0.0f, 0.56f, 0.52f, -0.66f, 0.78f, 0.44f, 0.66f, 0.78f, 0.44f);
            setParam ("motionOn", 1.0f); setParam ("motionMode", 1.0f); setParam ("motionShape", 11.0f); // 12 ORGANIC DRIFT
            setParam ("motionMic1", 0.0f); setParam ("motionMic2", 1.0f); setParam ("motionMic3", 1.0f); setParam ("motionMic4", 1.0f);
            setParam ("motionMirror", 2.0f); setParam ("motionRate", 2.0f); setParam ("motionDepthX", 0.86f); setParam ("motionDepthY", 0.80f);
            setParam ("chamberOn", 1.0f); setParam ("chamberType", 3.0f); setParam ("chamberMix", 0.22f); setParam ("chamberDecay", 0.84f);
            setParam ("eqType", 1.0f); setParam ("eqHighFreq", 4.0f); setParam ("eqHigh", 1.8f);
            break;

        // =====================================================================
        // F. FULL BAND, PA LINE ARRAY & AUX BUSES (37..40)
        // =====================================================================
        case 37: // 37. Full Band - Concert Hall Broadcast Mix
            setParam ("chainOrder", 4.0f); setParam ("source", 2.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("pairSpread", 1.12f); setParam ("roomAirTail", 0.48f);
            setMics (0.0f, 0.24f, 0.94f, 0.0f, 0.56f, 0.40f, -0.68f, 0.82f, 0.30f, 0.68f, 0.82f, 0.30f);
            setParam ("eqType", 0.0f); setParam ("eqTubeModel", 0.0f); setParam ("consoleDrive", 0.16f);
            setParam ("eqHpf", 38.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.2f); setParam ("eqHighFreq", 3.0f); setParam ("eqHigh", 1.4f);
            setParam ("compType", 2.0f); setParam ("compThresh", -14.5f); setParam ("compScFilter", 1.0f);
            break;

        case 38: // 38. PA System - Line Array + Subs (Stadium FOH)
            setParam ("chainOrder", 2.0f); setParam ("source", 9.0f); setParam ("room", 2.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAttack", 0.24f); setParam ("pairSpread", 1.18f); setParam ("roomAirTail", 0.44f);
            setMics (0.0f, 0.24f, 0.94f, 0.0f, 0.56f, 0.38f, -0.74f, 0.84f, 0.30f, 0.74f, 0.84f, 0.30f);
            setParam ("eqType", 3.0f); setParam ("eqTubeModel", 3.0f); setParam ("consoleDrive", 0.14f);
            setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.2f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 1.0f);
            setParam ("compType", 2.0f); setParam ("compThresh", -15.0f); setParam ("compScFilter", 1.0f);
            break;

        case 39: // 39. PA System - JBL Wedge Stage Re-Mic (Club)
            setParam ("chainOrder", 2.0f); setParam ("source", 3.0f); setParam ("monitorType", 2.0f); setParam ("room", 0.0f); setParam ("walls", 1.0f); setParam ("mainStereo", 1.0f);
            setParam ("roomAirTail", 0.34f);
            setMics (0.0f, 0.20f, 0.96f, 0.0f, 0.52f, 0.36f, -0.64f, 0.78f, 0.26f, 0.64f, 0.78f, 0.26f);
            setParam ("eqType", 3.0f); setParam ("eqTubeModel", 3.0f); setParam ("consoleDrive", 0.16f);
            setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.5f); setParam ("eqHighFreq", 2.0f); setParam ("eqHigh", 0.8f);
            setParam ("compType", 0.0f); setParam ("compThresh", -16.0f); setParam ("compMix", 0.75f);
            break;

        case 40: // 40. Aux 100% Wet - Concert Hall Reverb Bus
            setParam ("mode", 0.0f); setParam ("source", 0.0f); setParam ("room", 1.0f); setParam ("walls", 1.0f); setParam ("roomDeMud", 1.0f); setParam ("roomAirTail", 0.54f);
            setMics (0.0f, 0.18f, 0.0f, 0.0f, 0.52f, 0.60f, -0.78f, 0.84f, 0.60f, 0.78f, 0.84f, 0.60f);
            setParam ("eqOn", 1.0f); setParam ("eqHpf", 145.0f); setParam ("eqMidFreq", 0.0f); setParam ("eqMid", -1.5f); setParam ("compOn", 0.0f);
            break;

        default: break;
    }

    const int finalSrc = pSource != nullptr ? static_cast<int> (pSource->load (std::memory_order_relaxed)) : 0;
    sourceBox.setSelectedItemIndex (finalSrc, juce::dontSendNotification);
    const auto eqSlotU = static_cast<size_t> (std::clamp (activeEqSlot, 0, 3));
    const int finalEq = pEqSlotType[eqSlotU] != nullptr ? static_cast<int> (pEqSlotType[eqSlotU]->load (std::memory_order_relaxed)) : 0;
    lastEqModelIdx = -1;
    updateEqFreqLabelsForModel (finalEq);
    updateMonitorBoxForSource  (finalSrc);
    updateMotionModeUI   (pMotionMode   != nullptr ? static_cast<int> (pMotionMode->load (std::memory_order_relaxed))   : 0);
    updateMotionMirrorUI (pMotionMirror != nullptr ? static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)) : 1);
    updateChamberDecayFormatting (pChamberType != nullptr ? static_cast<int> (pChamberType->load (std::memory_order_relaxed)) : 1);
    if (showMotionTab)
        setRightPanelTab (1);
}

void ShangriLiveStudioEditor::rebuildPresetMenu (const juce::String& selectPathOrEmpty, int selectFactoryIdx)
{
    struct FactoryDef
    {
        const char* category;
        const char* name;
    };

    static constexpr std::array<FactoryDef, 41> factoryDefs {{
        { "",                   "00. Default - Blank Canvas" },
        { "Vocals",             "01. Vocal - Stadium Rock Lead (Slap + Throw)" },
        { "Vocals",             "02. Vocal - Club Intimate Lead (Tape Slap)" },
        { "Vocals",             "03. Vocal - Concert Hall Epic Arena" },
        { "Vocals",             "04. Vocal - Arena Ballad (Long Throw + Bloom)" },
        { "Vocals",             "05. Vocal - Close Mic NY Crush (Upfront FOH)" },
        { "Vocals",             "06. Vocal - Backing Choir 360 Stage Arch" },
        { "Vocals",             "07. Vocal - Tight Club Haas Doubler (L/R)" },
        { "Vocals",             "08. Vocal - Pure Parallel Slap & Throw (No Stage)" },
        { "360 Motion",         "09. 360 Microshift - F-B Linear Push-Pull (MIR:XY)" },
        { "360 Motion",         "10. 360 Breath - F-B Smooth Groove (Start 0 deg)" },
        { "360 Motion",         "11. 360 Pan - L-R Beat Ping-Pong (Start 270 deg)" },
        { "360 Motion",         "12. 360 Cross - Diagonal Stadium X (MIR: X)" },
        { "360 Motion",         "13. 360 Swell - Reverse Rush Ramp (85% Slow)" },
        { "360 Motion",         "14. 360 Arch - Dry Center / Deep Sides (Stage Arch)" },
        { "360 Motion",         "15. 360 Pendulum - Wide Sides / Deep Center (U-Arc)" },
        { "360 Motion",         "16. 360 Doppler - Stadium 65m Fly-By (Circle 360)" },
        { "360 Motion",         "17. 360 Quad - 4-Corner Arena Tour (Square)" },
        { "360 Motion",         "18. 360 Bloom - Mono-to-Wide Cinema (V-Bloom)" },
        { "Drums",              "19. Drums - Venue Club Punch (24m)" },
        { "Drums",              "20. Drums - Concert Hall Big Kit (34m)" },
        { "Drums",              "21. Drums - Stadium Massive Arena (65m)" },
        { "Drums",              "22. Drums - Transient-Safe Arena Bloom (Attack)" },
        { "Drums",              "23. Drums - Close Mic NY Slam + Clean Hall" },
        { "Drums",              "24. Drums - 360 Infinity Hall Swirl (Close Fixed)" },
        { "Drums",              "25. Drums - 360 Backbeat Comb Phaser (F-B Smooth)" },
        { "Guitars",            "26. Guitar - Venue Rock Cab Live (Mono)" },
        { "Guitars",            "27. Guitar - Stadium Wide Stereo Wall" },
        { "Guitars",            "28. Guitar - NAM / Pedalboard Line Direct Stadium" },
        { "Guitars",            "29. Guitar - NAM / Modeler FRFR White 12\" Club" },
        { "Guitars",            "30. Guitar - Dual Stereo FRFR Rig (Concert Hall)" },
        { "Guitars",            "31. Guitar - 360 Natural Microshift (Organic Drift)" },
        { "Guitars",            "32. Guitar - 360 Variable Haas Wall (F-B Linear)" },
        { "Bass & Keys",        "33. Bass - Venue Live Amp Weight (El Gringo NY)" },
        { "Bass & Keys",        "34. Bass - Modern Rig FRFR 15\" Arena" },
        { "Bass & Keys",        "35. Bass - Stadium Sub Anchor + Close Crush" },
        { "Bass & Keys",        "36. Synth / Keys - 360 Organic Drift Space (Stadium)" },
        { "Band, PA & Aux",     "37. Full Band - Concert Hall Broadcast Mix" },
        { "Band, PA & Aux",     "38. PA System - Line Array + Subs (Stadium FOH)" },
        { "Band, PA & Aux",     "39. PA System - JBL Wedge Stage Re-Mic (Club)" },
        { "Band, PA & Aux",     "40. Aux 100% Wet - Concert Hall Reverb Bus" }
    }};

    presetEntries.clear();
    presetBox.clear (juce::dontSendNotification);

    auto* rootMenu = presetBox.getRootMenu();
    if (rootMenu != nullptr)
    {
        rootMenu->addItem (1, factoryDefs[0].name);
        {
            PresetEntry e;
            e.menuId      = 1;
            e.isFactory   = true;
            e.factoryIdx  = 0;
            e.bankName    = "Factory";
            e.displayName = factoryDefs[0].name;
            presetEntries.push_back (e);
        }

        rootMenu->addSeparator();
        rootMenu->addSectionHeader ("FACTORY");

        static constexpr std::array<const char*, 6> categories {
            "Vocals", "360 Motion", "Drums", "Guitars", "Bass & Keys", "Band, PA & Aux"
        };

        for (const char* cat : categories)
        {
            juce::PopupMenu sub;
            for (int i = 1; i < static_cast<int> (factoryDefs.size()); ++i)
            {
                const auto& def = factoryDefs[static_cast<size_t> (i)];
                if (juce::String (def.category) != cat) continue;
                const int id = i + 1;
                sub.addItem (id, def.name);

                PresetEntry e;
                e.menuId      = id;
                e.isFactory   = true;
                e.factoryIdx  = i;
                e.bankName    = cat;
                e.displayName = def.name;
                presetEntries.push_back (e);
            }
            rootMenu->addSubMenu (cat, sub);
        }
    }

    int nextId = 100;
    const auto rootDir = ShangriLiveStudioProcessor::getPresetsRootFolder();
    if (rootDir.isDirectory() && rootMenu != nullptr)
    {
        juce::Array<juce::File> rootFiles;
        rootDir.findChildFiles (rootFiles, juce::File::findFiles, false, "*.shpreset;*.xml");
        rootFiles.sort();

        juce::Array<juce::File> bankDirs;
        rootDir.findChildFiles (bankDirs, juce::File::findDirectories, false);
        bankDirs.sort();

        std::vector<juce::File> orderedDirs;
        for (const auto& d : bankDirs)
            if (d.getFileName().equalsIgnoreCase ("User"))
                orderedDirs.push_back (d);
        for (const auto& d : bankDirs)
            if (! d.getFileName().equalsIgnoreCase ("User"))
                orderedDirs.push_back (d);

        bool addedUserHeader = false;
        auto ensureUserHeader = [&]
        {
            if (! addedUserHeader)
            {
                rootMenu->addSeparator();
                rootMenu->addSectionHeader ("USER / PACKS");
                addedUserHeader = true;
            }
        };

        if (! rootFiles.isEmpty())
        {
            ensureUserHeader();
            juce::PopupMenu customSub;
            for (const auto& f : rootFiles)
            {
                const int id = nextId++;
                const auto name = f.getFileNameWithoutExtension();
                customSub.addItem (id, name);
                PresetEntry e;
                e.menuId      = id;
                e.isFactory   = false;
                e.bankName    = "Custom";
                e.displayName = name;
                e.file        = f;
                presetEntries.push_back (e);
            }
            rootMenu->addSubMenu ("Custom", customSub);
        }

        for (const auto& dir : orderedDirs)
        {
            juce::Array<juce::File> files;
            dir.findChildFiles (files, juce::File::findFiles, false, "*.shpreset;*.xml");
            files.sort();
            if (files.isEmpty()) continue;

            ensureUserHeader();
            juce::PopupMenu bankSub;
            for (const auto& f : files)
            {
                const int id = nextId++;
                const auto name = f.getFileNameWithoutExtension();
                bankSub.addItem (id, name);
                PresetEntry e;
                e.menuId      = id;
                e.isFactory   = false;
                e.bankName    = dir.getFileName();
                e.displayName = name;
                e.file        = f;
                presetEntries.push_back (e);
            }
            rootMenu->addSubMenu (dir.getFileName(), bankSub);
        }
    }

    int targetMenuId = 1;
    bool matched = false;
    if (selectPathOrEmpty.isNotEmpty())
    {
        for (const auto& e : presetEntries)
        {
            if (! e.isFactory && e.file.getFullPathName() == selectPathOrEmpty)
            {
                targetMenuId = e.menuId;
                matched = true;
                break;
            }
        }
    }
    if (! matched && selectFactoryIdx >= 0 && selectFactoryIdx < static_cast<int> (factoryDefs.size()))
        targetMenuId = selectFactoryIdx + 1;

    activePresetMenuId = targetMenuId;
    presetBox.setSelectedId (targetMenuId, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::syncPresetBoxSelectionOnly (const juce::String& selectPathOrEmpty, int selectFactoryIdx)
{
    if (presetEntries.empty())
    {
        rebuildPresetMenu (selectPathOrEmpty, selectFactoryIdx);
        return;
    }

    int targetMenuId = 1;
    bool matched = false;
    if (selectPathOrEmpty.isNotEmpty())
    {
        for (const auto& e : presetEntries)
        {
            if (! e.isFactory && e.file.getFullPathName() == selectPathOrEmpty)
            {
                targetMenuId = e.menuId;
                matched = true;
                break;
            }
        }
    }
    if (! matched && selectFactoryIdx >= 0 && selectFactoryIdx < 41)
        targetMenuId = selectFactoryIdx + 1;

    activePresetMenuId = targetMenuId;
    presetBox.setSelectedId (targetMenuId, juce::dontSendNotification);
}

void ShangriLiveStudioEditor::selectPresetByMenuId (int menuId)
{
    for (const auto& e : presetEntries)
    {
        if (e.menuId != menuId) continue;

        activePresetMenuId = menuId;
        if (e.isFactory)
        {
            audioProcessor.apvts.state.setProperty ("currentPreset", e.factoryIdx, nullptr);
            audioProcessor.apvts.state.removeProperty ("currentPresetPath", nullptr);
            applyFactoryPreset (e.factoryIdx);
        }
        else if (e.file.existsAsFile())
        {
            if (audioProcessor.loadPresetFromFile (e.file, ioLockBtn.getToggleState()))
            {
                lastStateRevision = audioProcessor.getStateRevision();
                const int finalSrc = pSource != nullptr ? static_cast<int> (pSource->load (std::memory_order_relaxed)) : 0;
                updateMonitorBoxForSource (finalSrc);
                const int finalCh = pChamberType != nullptr ? static_cast<int> (pChamberType->load (std::memory_order_relaxed)) : 1;
                updateChamberDecayFormatting (finalCh);
                updateMotionModeUI   (pMotionMode   != nullptr ? static_cast<int> (pMotionMode->load (std::memory_order_relaxed))   : 0);
                updateMotionMirrorUI (pMotionMirror != nullptr ? static_cast<int> (pMotionMirror->load (std::memory_order_relaxed)) : 1);
                motionPad.repaint();
                roomPad.invalidateStage();
            }
        }
        return;
    }
}

void ShangriLiveStudioEditor::stepPreset (int delta)
{
    if (presetEntries.empty()) return;
    int curPos = 0;
    for (size_t i = 0; i < presetEntries.size(); ++i)
    {
        if (presetEntries[i].menuId == activePresetMenuId)
        {
            curPos = static_cast<int> (i);
            break;
        }
    }
    const int n = static_cast<int> (presetEntries.size());
    const int nextPos = (curPos + delta + n) % n;
    const int nextId = presetEntries[static_cast<size_t> (nextPos)].menuId;
    presetBox.setSelectedId (nextId, juce::sendNotificationSync);
}

void ShangriLiveStudioEditor::showPresetPackMenu()
{
    bool canDeleteCurrent = false;
    juce::File currentUserFile;
    for (const auto& e : presetEntries)
    {
        if (e.menuId == activePresetMenuId && ! e.isFactory && e.file.existsAsFile())
        {
            canDeleteCurrent = true;
            currentUserFile = e.file;
            break;
        }
    }

    juce::PopupMenu menu;
    menu.addItem (1, "Save Preset As (.shpreset)...");
    menu.addItem (2, "Import Preset Pack (.zip / .shpreset)...");
    menu.addSeparator();
    menu.addItem (3, "Delete Current User Preset", canDeleteCurrent);
    menu.addItem (4, "Refresh Banks");
    menu.addItem (5, "Open Presets Folder in Finder");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetMenuBtn),
                        [this, currentUserFile] (int result)
    {
        if (result == 1)      openSavePresetDialog();
        else if (result == 2) openImportPackDialog();
        else if (result == 3 && currentUserFile.existsAsFile())
        {
            currentUserFile.moveToTrash();
            audioProcessor.apvts.state.removeProperty ("currentPresetPath", nullptr);
            rebuildPresetMenu ({}, static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0)));
        }
        else if (result == 4)
        {
            rebuildPresetMenu (audioProcessor.apvts.state.getProperty ("currentPresetPath").toString(),
                               static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0)));
        }
        else if (result == 5)
        {
            auto dir = ShangriLiveStudioProcessor::getPresetsRootFolder().getChildFile ("User");
            dir.createDirectory();
            dir.getParentDirectory().revealToUser();
        }
    });
}

void ShangriLiveStudioEditor::openSavePresetDialog()
{
    auto userDir = ShangriLiveStudioProcessor::getPresetsRootFolder().getChildFile ("User");
    userDir.createDirectory();
    auto defaultFile = userDir.getChildFile ("My Shangri-Live Preset.shpreset");

    fileChooser = std::make_unique<juce::FileChooser> ("Save Shangri-Live Studio Preset (.shpreset)", defaultFile, "*.shpreset");
    auto flags = juce::FileBrowserComponent::saveMode
               | juce::FileBrowserComponent::canSelectFiles
               | juce::FileBrowserComponent::warnAboutOverwriting;

    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (! target.hasFileExtension (".shpreset"))
            target = target.withFileExtension (".shpreset");

        if (audioProcessor.savePresetToFile (target))
        {
            audioProcessor.apvts.state.setProperty ("currentPresetPath", target.getFullPathName(), nullptr);
            rebuildPresetMenu (target.getFullPathName(), -1);
        }
    });
}

void ShangriLiveStudioEditor::openImportPackDialog()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Import Preset Pack (.zip or .shpreset)", juce::File{}, "*.zip;*.shpreset");
    auto flags = juce::FileBrowserComponent::openMode
               | juce::FileBrowserComponent::canSelectFiles
               | juce::FileBrowserComponent::canSelectMultipleItems;

    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        const auto results = fc.getResults();
        if (results.isEmpty()) return;

        auto rootDir = ShangriLiveStudioProcessor::getPresetsRootFolder();
        rootDir.createDirectory();
        juce::String firstImportedPath;

        for (const auto& f : results)
        {
            if (! f.existsAsFile()) continue;

            if (f.hasFileExtension (".zip"))
            {
                juce::ZipFile zip (f);
                auto bankDir = rootDir.getChildFile (f.getFileNameWithoutExtension());
                bankDir.createDirectory();

                for (int i = 0; i < zip.getNumEntries(); ++i)
                {
                    if (const auto* entry = zip.getEntry (i))
                    {
                        if (entry->isSymbolicLink || entry->filename.endsWithChar ('/')) continue;
                        if (entry->filename.contains ("__MACOSX") || entry->filename.startsWithChar ('.')) continue;

                        const juce::String rawName  = entry->filename.replaceCharacter ('\\', '/');
                        const juce::String safeName = rawName.fromLastOccurrenceOf ("/", false, false);
                        if (safeName.isEmpty() || safeName.startsWithChar ('.')) continue;
                        if (! safeName.endsWithIgnoreCase (".shpreset") && ! safeName.endsWithIgnoreCase (".xml"))
                            continue;

                        auto destFile = bankDir.getChildFile (safeName);
                        if (auto stream = std::unique_ptr<juce::InputStream> (zip.createStreamForEntry (i)))
                        {
                            destFile.deleteFile();
                            if (auto out = destFile.createOutputStream())
                            {
                                out->writeFromInputStream (*stream, -1);
                                out->flush();
                                if (firstImportedPath.isEmpty())
                                    firstImportedPath = destFile.getFullPathName();
                            }
                        }
                    }
                }
            }
            else if (f.hasFileExtension (".shpreset") || f.hasFileExtension (".xml"))
            {
                auto userDir = rootDir.getChildFile ("User");
                userDir.createDirectory();
                auto destFile = userDir.getChildFile (f.getFileName());
                if (f.copyFileTo (destFile) && firstImportedPath.isEmpty())
                    firstImportedPath = destFile.getFullPathName();
            }
        }

        rebuildPresetMenu (firstImportedPath.isNotEmpty()
                               ? firstImportedPath
                               : audioProcessor.apvts.state.getProperty ("currentPresetPath").toString(),
                           static_cast<int> (audioProcessor.apvts.state.getProperty ("currentPreset", 0)));
    });
}

void ShangriLiveStudioEditor::updateAbButtonsUI()
{
    lastAbSlotUi = audioProcessor.getActiveAbSlot();
    abABtn.setToggleState (lastAbSlotUi == 0, juce::dontSendNotification);
    abBBtn.setToggleState (lastAbSlotUi == 1, juce::dontSendNotification);
    abCopyBtn.setButtonText (lastAbSlotUi == 0 ? "A>B" : "B>A");
}

void ShangriLiveStudioEditor::updateChamberDecayFormatting (int chamberIdx)
{
    lastChamberTypeIdx = std::clamp (chamberIdx, 0, 4);
    static constexpr std::array<float, 4> naturalRt60 { 1.9f, 3.8f, 5.6f, 3.4f };

    if (lastChamberTypeIdx == 4)
    {
        chDecayLbl.setText ("DECAY (IR)", juce::dontSendNotification);
        chDecaySlider.textFromValueFunction = [] (double val)
        {
            return juce::String (static_cast<int> (std::round (val * 100.0))) + "%";
        };
    }
    else
    {
        const float maxSec = naturalRt60[static_cast<size_t> (lastChamberTypeIdx)];
        const float minSec = maxSec * 0.15f;
        chDecayLbl.setText ("DECAY (" + juce::String (minSec, 1) + "-" + juce::String (maxSec, 1) + "s)",
                            juce::dontSendNotification);
        chDecaySlider.textFromValueFunction = [maxSec] (double val)
        {
            const float sec = static_cast<float> (val) * maxSec;
            return juce::String (sec, sec < 1.0f ? 2 : 1) + " s";
        };
    }
    chDecaySlider.updateText();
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

void ShangriLiveStudioEditor::setupKnob (juce::Slider& slider, juce::Label& label, const juce::String& text,
                                         LiveKnobStyle style, int dragSensitivityPx)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
    slider.setNumDecimalPlacesToDisplay (2);
    slider.setMouseDragSensitivity (std::max (160, dragSensitivityPx));
    slider.setVelocityBasedMode (false);
    slider.getProperties().set ("knobStyle", static_cast<int> (style));
    slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffd2deeb));
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    canvasRoot.addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    const juce::Colour lblCol = (style == LiveKnobStyle::MotionMint)  ? juce::Colour (0xff6eecc8)
                              : (style == LiveKnobStyle::CompGraphite) ? juce::Colour (0xffcdd8e3)
                              : (style == LiveKnobStyle::ChamberCyan)  ? juce::Colour (0xff8ce0ff)
                                                                       : juce::Colour (0xff8fd4ff);
    label.setColour (juce::Label::textColourId, lblCol);
    label.setFont (juce::Font (juce::FontOptions (8.8f).withStyle ("Bold")));
    canvasRoot.addAndMakeVisible (label);
}

void ShangriLiveStudioEditor::setupStandKnob (juce::Slider& slider, juce::TextButton& selectBtn, const juce::String& text, int standIdx)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
    slider.setNumDecimalPlacesToDisplay (2);
    slider.setMouseDragSensitivity (350);
    slider.setVelocityBasedMode (false);
    slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffd2deeb));
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.onDragStart = [this, standIdx] { roomPad.setSelectedStand (standIdx); };
    canvasRoot.addAndMakeVisible (slider);

    selectBtn.setButtonText (text);
    selectBtn.setClickingTogglesState (false);
    selectBtn.getProperties().set ("consoleKeycap", true);
    selectBtn.setColour (juce::TextButton::textColourOnId,  juce::Colour (0xffe8fff8));
    selectBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff9eb4cc));
    selectBtn.onClick = [this, standIdx] { roomPad.setSelectedStand (standIdx); };
    canvasRoot.addAndMakeVisible (selectBtn);
}

void ShangriLiveStudioEditor::setupCombo (juce::ComboBox& box, const juce::StringArray& items, juce::Label& label, const juce::String& text)
{
    box.addItemList (items, 1);
    canvasRoot.addAndMakeVisible (box);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centredLeft);
    label.setColour (juce::Label::textColourId, juce::Colour (0xffa8b8c9));
    label.setFont (juce::Font (juce::FontOptions (8.9f).withStyle ("Bold")));
    canvasRoot.addAndMakeVisible (label);
}

void ShangriLiveStudioEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0d1117));
}

void ShangriLiveStudioEditor::setViewMode (LiveViewMode nextMode)
{
    if (viewMode == nextMode) return;
    const bool wasRack = (viewMode == LiveViewMode::Rack);
    viewMode = nextMode;
    const bool isRack = (viewMode == LiveViewMode::Rack);

    // En Modo Rack siempre refleja el MAIN FOH EQ para cero ambiguedad
    if (isRack && activeEqSlot != 0)
        setActiveEqSlot (0);

    updateViewModeButtonsUI();
    updateRackStageStatusUI();

    const int logH = isRack ? 470 : 790;

    // Pre-hornea el fondo 2x y acomoda controles ANTES de redimensionar la ventana -> 0 sobresaltos!
    (void) assets->getOrCreateEditorBg (1260, logH, viewMode);
    canvasRoot.setBounds (0, 0, 1260, logH);
    layoutControls();

    if (wasRack != isRack)
    {
        const juce::ScopedValueSetter<bool> switchGuard (isSwitchingViewMode, true);
        viewSwitchGraceTicks = 5;
        const float sc = std::clamp (uiScaleDirty ? pendingUiScale : lastSavedUiScale, 0.75f, 1.35f);
        const double aspect = 1260.0 / static_cast<double> (logH);
        const int targetW = static_cast<int> (std::round (1260.0f * sc));
        const int targetH = static_cast<int> (std::round (static_cast<double> (targetW) / aspect));
        const int minW = 945, maxW = 1701;
        const int minH = static_cast<int> (std::floor (static_cast<double> (minW) / aspect));
        const int maxH = static_cast<int> (std::ceil  (static_cast<double> (maxW) / aspect));

        canvasRoot.setTransform (juce::AffineTransform::scale (sc));

        if (auto* c = getConstrainer())
            c->setFixedAspectRatio (0.0);
        setResizeLimits (minW, minH, maxW, maxH);
        setSize (targetW, targetH);
        if (auto* c = getConstrainer())
            c->setFixedAspectRatio (aspect);
    }

    repaint();
    canvasRoot.repaint();
}

void ShangriLiveStudioEditor::updateViewModeButtonsUI()
{
    viewRackBtn.setToggleState   (viewMode == LiveViewMode::Rack,   juce::dontSendNotification);
    viewStudioBtn.setToggleState (viewMode == LiveViewMode::Studio, juce::dontSendNotification);
    viewStageBtn.setToggleState  (viewMode == LiveViewMode::Stage,  juce::dontSendNotification);
}

void ShangriLiveStudioEditor::updateRackStageStatusUI()
{
    lastRoomOnUi  = (pRoomOn == nullptr) || (pRoomOn->load (std::memory_order_relaxed) >= 0.5f);
    lastRoomIdxUi = pRoom != nullptr ? std::clamp (static_cast<int> (pRoom->load (std::memory_order_relaxed)), 0, 2) : 0;
    static constexpr std::array<const char*, 3> rmNames { "VENUE", "CONCERT", "STADIUM" };
    rackStageBtn.setToggleState (lastRoomOnUi, juce::dontSendNotification);
    rackStageBtn.setButtonText  (lastRoomOnUi ? (juce::String ("STAGE ON: ") + rmNames[static_cast<size_t> (lastRoomIdxUi)])
                                              : "STAGE: BYPASSED");
}

void ShangriLiveStudioEditor::resized()
{
    // Reposiciona el ResizableCornerComponent nativo de JUCE en Rack (470px) y Studio/Stage (790px)!
    juce::AudioProcessorEditor::resized();

    const float logH   = (viewMode == LiveViewMode::Rack) ? 470.0f : 790.0f;
    const float scaleX = static_cast<float> (getWidth())  / 1260.0f;
    const float scaleY = static_cast<float> (getHeight()) / logH;

    const bool inSwitch  = isSwitchingViewMode || (viewSwitchGraceTicks > 0);
    const float rawScale = inSwitch ? scaleX : std::min (scaleX, scaleY);
    const float scale    = std::clamp (rawScale, 0.75f, 1.35f);
    const float offX     = std::max (0.0f, (static_cast<float> (getWidth())  - 1260.0f * scale) * 0.5f);
    const float offY     = inSwitch ? 0.0f : std::max (0.0f, (static_cast<float> (getHeight()) - logH * scale) * 0.5f);
    canvasRoot.setTransform (juce::AffineTransform::scale (scale).translated (offX, offY));

    if (! inSwitch && std::abs (scale - pendingUiScale) > 0.003f)
    {
        pendingUiScale = scale;
        uiScaleDirty   = true;
    }
}

void ShangriLiveStudioEditor::layoutControls()
{
    modeLbl.setBounds       (390, 10, 96, 13);  modeBox.setBounds       (390, 25, 100, 25);
    chainLbl.setBounds      (500, 10, 165, 13); chainBox.setBounds      (500, 25, 176, 25);
    phaseAlignBtn.setBounds (688, 9,  112, 23);
    phaseInvBtn.setBounds   (688, 36, 112, 23);
    vuMeter.setBounds       (812, 6,  312, 56);
    vuModeBtn.setBounds     (1134, 20, 94, 26);

    presetLbl.setBounds     (26,  73, 46,  22);
    prevPresetBtn.setBounds (74,  73, 22,  22);
    presetBox.setBounds     (98,  73, 216, 22);
    nextPresetBtn.setBounds (316, 73, 22,  22);
    presetMenuBtn.setBounds (342, 73, 44,  22);

    abABtn.setBounds        (402, 73, 24,  22);
    abBBtn.setBounds        (428, 73, 24,  22);
    abCopyBtn.setBounds     (454, 73, 36,  22);

    snapCenterBtn.setBounds (518, 73, 104, 22);
    link34Btn.setBounds     (628, 73, 82,  22);
    centerSelBtn.setBounds  (716, 73, 92,  22);
    rackStageBtn.setBounds  (518, 73, 196, 22);

    hqModeBtn.setBounds     (872,  73, 132, 22);
    tipsBtn.setBounds       (1012, 73, 66,  22);
    viewRackBtn.setBounds   (1086, 73, 44,  22);
    viewStudioBtn.setBounds (1132, 73, 50,  22);
    viewStageBtn.setBounds  (1184, 73, 48,  22);

    const bool isRack       = (viewMode == LiveViewMode::Rack);
    const bool isStage      = (viewMode == LiveViewMode::Stage);
    const bool isStudio     = (viewMode == LiveViewMode::Studio);
    const bool showChambers = isStudio && (rightPanelTab == 0);
    const bool showMotion   = isStudio && (rightPanelTab == 1);

    snapCenterBtn.setVisible (! isRack);
    link34Btn.setVisible     (! isRack);
    centerSelBtn.setVisible  (! isRack);
    rackStageBtn.setVisible  (isRack);

    // Stage 3D + faders visibles en STUDIO y STAGE (ocultos en RACK -> 0% GPU!)
    for (auto* c : std::initializer_list<juce::Component*> {
        &roomPad, &roomDeMudBtn, &mainStereoBtn, &roomOnBtn,
        &mic1SelBtn, &mic1GainSlider, &solo1Btn,
        &mic2SelBtn, &mic2GainSlider, &solo2Btn,
        &mic3SelBtn, &mic3GainSlider, &solo3Btn,
        &mic4SelBtn, &mic4GainSlider, &solo4Btn,
        &pairWidthLbl, &pairWidthSlider, &stageAttackLbl, &stageAttackSlider, &airTailLbl, &airTailSlider
    })
    {
        c->setVisible (! isRack);
    }

    // Controles visibles en RACK y STUDIO (ocultos en STAGE)
    for (auto* c : std::initializer_list<juce::Component*> {
        &liveFxBtn, &eqTubeBox, &inGainLbl, &inGainSlider, &driveLbl, &driveSlider,
        &eqOnBtn, &eqTypeBox, &eqHpfKnob, &eqLowDualKnob, &eqMidDualKnob, &eqHighDualKnob,
        &compOnBtn, &parCompOnBtn, &compBox, &compThreshLbl, &compThreshSlider, &compMixLbl, &compMixSlider,
        &outGainLbl, &outGainSlider, &monoCheckBtn, &ioLockBtn
    })
    {
        c->setVisible (! isStage);
    }

    // Controles de Chambers + 360 ON visibles en RACK o segun pestana en STUDIO
    for (auto* c : std::initializer_list<juce::Component*> {
        &chamberOnBtn, &chamberBox, &chMixLbl, &chMixSlider, &chDecayLbl, &chDecaySlider
    })
    {
        c->setVisible (isRack || showChambers);
    }
    motionOnBtn.setVisible (isRack || showMotion);

    // Controles exclusivos de STUDIO (Chambers extra, 360 extra, EQ tabs, LiveFX details, etc.)
    for (auto* c : std::initializer_list<juce::Component*> {
        &liveFxModeLbl, &liveFxModeBox, &liveFxToneLbl, &liveFxToneBox,
        &liveFxTimeLbl, &liveFxTimeSlider, &liveFxMixLbl, &liveFxMixSlider,
        &sourceLbl, &monitorLbl, &roomLbl, &wallsLbl, &eqTubeLbl,
        &chambersTabBtn, &motionTabBtn,
        &eqSlotMainBtn, &eqSlotMic2Btn, &eqSlotMic3Btn, &eqSlotMic4Btn, &eqSlotInfoLbl, &eqTypeLbl,
        &compLbl, &compScLinkBtn, &compScFiltBtn, &parAmtLbl, &parAmtSlider, &parRouteLbl, &parRouteBox
    })
    {
        c->setVisible (isStudio);
    }

    for (auto* c : std::initializer_list<juce::Component*> {
        &chamberLbl, &loadIRBtn, &irNameLbl, &chPreLbl, &chPreSlider, &chWidthLbl, &chWidthSlider
    })
    {
        c->setVisible (showChambers);
    }

    for (auto* c : std::initializer_list<juce::Component*> {
        &motionModeBtn, &motionMic1Btn, &motionMic2Btn, &motionMic3Btn, &motionMic4Btn, &motionMirrorBtn,
        &motionPad, &motionShapeSelector,
        &motionRevBtn, &motionRetrigBtn, &motionSyncBtn, &motionRateBox,
        &motionDepthXLbl, &motionDepthXSlider, &motionDepthYLbl, &motionDepthYSlider, &motionStartLbl, &motionStartSlider
    })
    {
        c->setVisible (showMotion);
    }

    // Selectores de Stage visibles tanto en STUDIO como en STAGE (Expanded)!
    for (auto* c : std::initializer_list<juce::Component*> { &sourceBox, &monitorBox, &roomBox, &wallsBox })
        c->setVisible (! isRack);

    if (isRack)
    {
        chamberOnBtn.setButtonText ("CH ON");
        motionOnBtn.setButtonText  ("360 ON");

        // 1. PREAMP & LIVE FX (24..202, y=108..458)
        liveFxBtn.setBounds      (36,  142, 154, 20);
        eqTubeBox.setBounds      (36,  170, 154, 23);
        inGainLbl.setBounds      (65,  212, 96,  12); inGainSlider.setBounds    (75,  226, 76, 88);
        driveLbl.setBounds       (65,  328, 96,  12); driveSlider.setBounds     (75,  342, 76, 88);

        // 2. FOH CONSOLE EQ (MAIN) (210..706, y=108..458) — 4 perillas hardware generosas!
        eqOnBtn.setBounds        (224, 142, 76,  20);
        eqTypeBox.setBounds      (332, 166, 252, 24);
        eqHpfKnob.setBounds      (218, 214, 120, 180);
        eqLowDualKnob.setBounds  (338, 214, 120, 180);
        eqMidDualKnob.setBounds  (458, 214, 120, 180);
        eqHighDualKnob.setBounds (578, 214, 120, 180);

        // 3. DYNAMICS (714..906, y=108..458)
        compOnBtn.setBounds      (726, 142, 78,  20);
        parCompOnBtn.setBounds   (810, 142, 84,  20);
        compBox.setBounds        (726, 170, 168, 23);
        compThreshLbl.setBounds  (762, 212, 96,  12); compThreshSlider.setBounds (772, 226, 76, 88);
        compMixLbl.setBounds     (762, 328, 96,  12); compMixSlider.setBounds    (772, 342, 76, 88);

        // 4. CHAMBERS & 360 (914..1104, y=108..458)
        chamberOnBtn.setBounds   (926,  142, 78,  20);
        motionOnBtn.setBounds    (1010, 142, 82,  20);
        chamberBox.setBounds     (926,  170, 166, 23);
        chMixLbl.setBounds       (961,  212, 96,  12); chMixSlider.setBounds      (971, 226, 76, 88);
        chDecayLbl.setBounds     (951,  328, 116, 12); chDecaySlider.setBounds    (971, 342, 76, 88);

        // 5. MASTER (1112..1236, y=108..458)
        outGainLbl.setBounds     (1130, 206, 88,  12); outGainSlider.setBounds    (1131, 220, 86, 100);
        monoCheckBtn.setBounds   (1122, 370, 104, 22);
        ioLockBtn.setBounds      (1122, 400, 104, 22);
        return;
    }

    chamberOnBtn.setButtonText ("ON");
    motionOnBtn.setButtonText  ("ON");

    if (isStage)
    {
        // Selectores directos de Source, PA/Monitor, Venue y Acoustics en la barra superior de Expanded Stage!
        sourceBox.setBounds      (192, 113, 126, 20);
        monitorBox.setBounds     (324, 113, 126, 20);
        roomBox.setBounds        (456, 113, 118, 20);
        wallsBox.setBounds       (580, 113, 118, 20);

        roomDeMudBtn.setBounds   (928,  113, 80,  20);
        mainStereoBtn.setBounds  (1016, 113, 114, 20);
        roomOnBtn.setBounds      (1138, 113, 86,  20);
        roomPad.setBounds        (36,   138, 1188, 534);

        const int yBtn = 678, yKnb = 698;
        mic1SelBtn.setBounds     (72,   yBtn, 76, 17); mic1GainSlider.setBounds    (76,   yKnb, 68, 68); solo1Btn.setBounds (146, yKnb + 18, 22, 22);
        mic2SelBtn.setBounds     (228,  yBtn, 76, 17); mic2GainSlider.setBounds    (232,  yKnb, 68, 68); solo2Btn.setBounds (302, yKnb + 18, 22, 22);
        mic3SelBtn.setBounds     (384,  yBtn, 76, 17); mic3GainSlider.setBounds    (388,  yKnb, 68, 68); solo3Btn.setBounds (458, yKnb + 18, 22, 22);
        mic4SelBtn.setBounds     (540,  yBtn, 76, 17); mic4GainSlider.setBounds    (544,  yKnb, 68, 68); solo4Btn.setBounds (614, yKnb + 18, 22, 22);
        pairWidthLbl.setBounds   (696,  yBtn + 2, 92, 13); pairWidthSlider.setBounds   (708,  yKnb, 68, 68);
        stageAttackLbl.setBounds (848,  yBtn + 2, 98, 13); stageAttackSlider.setBounds (864,  yKnb, 68, 68);
        airTailLbl.setBounds     (1012, yBtn + 2, 92, 13); airTailSlider.setBounds     (1024, yKnb, 68, 68);
        return;
    }

    // STUDIO (Vista completa 1260x790)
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

    mic1SelBtn.setBounds     (306, 467, 68, 16); mic1GainSlider.setBounds    (308, 485, 60, 65); solo1Btn.setBounds (370, 501, 18, 18);
    mic2SelBtn.setBounds     (398, 467, 72, 16); mic2GainSlider.setBounds    (402, 485, 60, 65); solo2Btn.setBounds (464, 501, 18, 18);
    mic3SelBtn.setBounds     (494, 467, 68, 16); mic3GainSlider.setBounds    (496, 485, 60, 65); solo3Btn.setBounds (558, 501, 18, 18);
    mic4SelBtn.setBounds     (588, 467, 68, 16); mic4GainSlider.setBounds    (590, 485, 60, 65); solo4Btn.setBounds (652, 501, 18, 18);
    pairWidthLbl.setBounds   (680, 469, 78, 13); pairWidthSlider.setBounds   (689, 485, 60, 65);
    stageAttackLbl.setBounds (762, 469, 92, 13); stageAttackSlider.setBounds (778, 485, 60, 65);
    airTailLbl.setBounds     (858, 469, 76, 13); airTailSlider.setBounds     (866, 485, 60, 65);

    chambersTabBtn.setBounds (974,  112, 124, 22);
    motionTabBtn.setBounds   (1102, 112, 120, 22);

    chamberOnBtn.setBounds (1154, 141, 72,  20);
    chamberLbl.setBounds   (972,  144, 160, 13); chamberBox.setBounds (972, 164, 252, 24);
    loadIRBtn.setBounds    (972,  196, 114, 24); irNameLbl.setBounds  (1092, 196, 132, 24);
    chMixLbl.setBounds     (990,  244, 96,  13); chMixSlider.setBounds   (998,  259, 80, 86);
    chDecayLbl.setBounds   (1102, 244, 112, 13); chDecaySlider.setBounds (1118, 259, 80, 86);
    chPreLbl.setBounds     (990,  384, 96,  13); chPreSlider.setBounds   (998,  399, 80, 86);
    chWidthLbl.setBounds   (1110, 384, 96,  13); chWidthSlider.setBounds (1118, 399, 80, 86);

    motionOnBtn.setBounds         (968,  139, 42,  21);
    motionModeBtn.setBounds       (1013, 139, 50,  21);
    motionMic1Btn.setBounds       (1066, 139, 23,  21);
    motionMic2Btn.setBounds       (1091, 139, 23,  21);
    motionMic3Btn.setBounds       (1116, 139, 23,  21);
    motionMic4Btn.setBounds       (1141, 139, 23,  21);
    motionMirrorBtn.setBounds     (1167, 139, 61,  21);
    motionPad.setBounds           (968,  164, 260, 143);
    motionShapeSelector.setBounds (968,  311, 260, 102);
    motionRevBtn.setBounds        (968,  418, 48,  21);
    motionRetrigBtn.setBounds     (1020, 418, 64,  21);
    motionSyncBtn.setBounds       (1088, 418, 58,  21);
    motionRateBox.setBounds       (1150, 418, 78,  21);
    motionDepthXLbl.setBounds     (968,  446, 86, 13); motionDepthXSlider.setBounds (976,  460, 70, 84);
    motionDepthYLbl.setBounds     (1055, 446, 86, 13); motionDepthYSlider.setBounds (1063, 460, 70, 84);
    motionStartLbl.setBounds      (1142, 446, 86, 13); motionStartSlider.setBounds  (1150, 460, 70, 84);

    eqSlotMainBtn.setBounds  (178, 573, 54,  20);
    eqSlotMic2Btn.setBounds  (236, 573, 60,  20);
    eqSlotMic3Btn.setBounds  (300, 573, 62,  20);
    eqSlotMic4Btn.setBounds  (366, 573, 62,  20);
    eqOnBtn.setBounds        (516, 573, 72,  21);
    eqTypeLbl.setBounds      (38,  596, 80,  12); eqTypeBox.setBounds (124, 594, 210, 21);
    eqSlotInfoLbl.setBounds  (342, 595, 246, 20);
    eqHpfKnob.setBounds      (36,  620, 134, 148);
    eqLowDualKnob.setBounds  (174, 620, 134, 148);
    eqMidDualKnob.setBounds  (312, 620, 134, 148);
    eqHighDualKnob.setBounds (450, 620, 134, 148);

    compOnBtn.setBounds     (998, 573, 78, 21);
    compLbl.setBounds       (626, 595, 140, 12); compBox.setBounds       (626, 608, 152, 21);
    compScLinkBtn.setBounds (786, 595, 114, 19);
    compScFiltBtn.setBounds (786, 617, 114, 19);

    compThreshLbl.setBounds (632, 648, 86, 13); compThreshSlider.setBounds (638, 662, 74, 84);
    compMixLbl.setBounds    (762, 648, 86, 13); compMixSlider.setBounds    (768, 662, 74, 84);

    parCompOnBtn.setBounds  (930, 598, 144, 20);
    parAmtLbl.setBounds     (958, 624, 88,  12); parAmtSlider.setBounds (966, 637, 72, 78);
    parRouteLbl.setBounds   (934, 722, 136, 12); parRouteBox.setBounds  (934, 735, 136, 21);

    outGainLbl.setBounds    (1124, 598, 88,  13); outGainSlider.setBounds (1130, 612, 76, 88);
    monoCheckBtn.setBounds  (1114, 710, 108, 22);
    ioLockBtn.setBounds     (1114, 738, 108, 22);
}
