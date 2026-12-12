#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include <array>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

enum class LiveViewMode : int
{
    Rack   = 0,
    Studio = 1,
    Stage  = 2
};

enum class LiveKnobStyle : int
{
    BrushedSteel = 0,
    CompGraphite = 1,
    ChamberCyan  = 2,
    EqInnerSteel = 3,
    MotionMint   = 4
};

//==============================================================================
// Cache compartido en RAM (1 sola copia para todas las instancias abiertas):
// Imagenes base, perillas 2x por zona, caratulas VU FOH 2x, fondo chasis 2x
// y fondos de las 3 salas (Venue / Concert Hall / Stadium) en Retina 2x.
//==============================================================================
struct SharedLiveAssets
{
    SharedLiveAssets();

    const juce::Image& getOrCreateKnobCapCache (int diameterPx, LiveKnobStyle style = LiveKnobStyle::BrushedSteel);
    const juce::Image& getOrCreateVuFaceplate (int width, int height, bool showGR);
    const juce::Image& getOrCreateEditorBg (int width, int height, LiveViewMode viewMode);
    const juce::Image& getOrCreateStageRoomBg (int roomIdx, int width, int height);

    // Carga bajo demanda (Lazy Loading): decodifica cada recinto y fuente solo cuando se usa (~70% menos RAM UI!)
    const juce::Image& getSourceImage (int idx);
    const juce::Image& getPaLineArrayImage();
    const juce::Image& getFrfrGuitarImage();
    const juce::Image& getFrfrBassImage();
    const juce::Image& getLineDirectImage();

    const juce::Image& getMicHoloImage (int idx); // Lazy: hornea holograma menta solo si 360 Motion anima ese atril

    juce::Image neonTitleImg;
    std::array<juce::Image, 4> micImgs; // 0: Stage Close, 1: FOH Pair, 2: Shotgun L, 3: Shotgun R

private:
    juce::Image loadVenueRawTemp (int roomIdx) const;
    juce::Image loadChassisTemp() const;
    static juce::Image loadBinaryResourceImage (int resIdx);

    std::array<int, 3> venueResIdx { -1, -1, -1 }; // 0: Venue Club, 1: Concert Hall, 2: Stadium
    std::array<int, 7> sourceResIdx { -1, -1, -1, -1, -1, -1, -1 };
    int chassisResIdx = -1;
    int paLineArrayResIdx = -1, frfrGuitarResIdx = -1, frfrBassResIdx = -1, lineDirectResIdx = -1;

    std::array<juce::Image, 4> micHoloImgs;
    std::array<juce::Image, 7> sourceImgs;
    juce::Image paLineArrayImg, frfrGuitarImg, frfrBassImg, lineDirectImg;
    std::map<std::pair<int, int>, juce::Image> knobCapCache;

    juce::Image vuFaceOut, vuFaceGr;
    int vuOutW = 0, vuOutH = 0;
    int vuGrW  = 0, vuGrH  = 0;

    juce::Image bgNormal, bgExpanded, bgRack;
    int bgNormW = 0, bgNormH = 0;
    int bgExpW  = 0, bgExpH  = 0;
    int bgRackW = 0, bgRackH = 0;

    std::array<juce::Image, 6> stageRoomCache;
    std::array<int, 6> stageRoomW { 0, 0, 0, 0, 0, 0 }, stageRoomH { 0, 0, 0, 0, 0, 0 };
};

//==============================================================================
// TouringMetalLookAndFeel (Aluminio Cepillado + Grafito + Cyan FOH + Ambar 360)
//==============================================================================
class TouringMetalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TouringMetalLookAndFeel();

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override;

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox& box) override;

    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour& backgroundColour,
                               bool isHighlighted, bool isDown) override;

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                           bool isHighlighted, bool isDown) override;

private:
    juce::SharedResourcePointer<SharedLiveAssets> assets;
};

class UserComboBox : public juce::ComboBox
{
public:
    std::function<void()> onUserPopupOpened;

    void showPopup() override
    {
        if (onUserPopupOpened) onUserPopupOpened();
        juce::ComboBox::showPopup();
    }
};

//==============================================================================
// LiveMiniIconButton (Botones vectoriales nitidos para <, >, Undo y Redo en barra)
//==============================================================================
class LiveMiniIconButton : public juce::Button
{
public:
    enum class IconType { Prev, Next, Undo, Redo };

    LiveMiniIconButton (const juce::String& name, IconType type)
        : juce::Button (name), iconType (type)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override;

private:
    IconType iconType;
};

//==============================================================================
// LivePanelTabButton (Pestana de rack con mini LED de estado activo independiente)
//==============================================================================
class LivePanelTabButton : public juce::Button
{
public:
    LivePanelTabButton (const juce::String& name, juce::Colour accentCol)
        : juce::Button (name), accent (accentCol)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void setSelected (bool sel) { if (selected != sel) { selected = sel; repaint(); } }
    void setModuleActive (bool act) { if (moduleActive != act) { moduleActive = act; repaint(); } }

    void paintButton (juce::Graphics& g, bool isMouseOverButton, bool) override;

private:
    juce::Colour accent;
    bool selected = false;
    bool moduleActive = false;
};

//==============================================================================
// LiveAnalogHpfKnob (Hardware HPF FOH en acero cepillado con serigrafia 420px)
//==============================================================================
class LiveAnalogHpfKnob : public juce::Component
{
public:
    explicit LiveAnalogHpfKnob (juce::AudioProcessorValueTreeState& apvtsRef);
    void rebindParameter (juce::AudioProcessorValueTreeState& apvtsRef, const juce::String& paramId);
    std::function<void (float)> onUserValueChanged;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

private:
    float valueToAngle (float hz) const noexcept;

    juce::SharedResourcePointer<SharedLiveAssets> assets;
    std::unique_ptr<juce::ParameterAttachment> hpfAtt;
    float currentHz = 20.0f;
    float dragStartHz = 20.0f;
    float dragStartY = 0.0f;
    bool isDragging = false;
    bool isHovered = false;
};

//==============================================================================
// LiveDualConcentricEqKnob (Perilla Concentrica Doble FOH — 0 Menus!)
// - Anillo exterior grafito estriado: 5 frecuencias autenticas por consola
// - Centro acero cepillado: ganancia (-12..+12 dB) con peso tactil (420 px)
//==============================================================================
class LiveDualConcentricEqKnob : public juce::Component
{
public:
    LiveDualConcentricEqKnob (juce::AudioProcessorValueTreeState& apvtsRef,
                              const juce::String& titleText,
                              const juce::String& unitText,
                              const juce::String& gainParamId,
                              const juce::String& freqParamId,
                              const juce::StringArray& freqLabelsList);

    void setFreqLabels (const juce::StringArray& newLabels);
    void rebindParameters (juce::AudioProcessorValueTreeState& apvtsRef,
                           const juce::String& gainParamId,
                           const juce::String& freqParamId);
    std::function<void (float)> onUserGainChanged;
    std::function<void (int)>   onUserFreqChanged;

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    enum class DragTarget { None, InnerGain, OuterFreq };

    juce::Point<float> getDialCentre() const noexcept;
    float getOuterRadius() const noexcept;
    float getInnerRadius() const noexcept;
    float freqIndexToAngle (int idx) const noexcept;
    int findClickedFreqLabel (juce::Point<float> pt) const noexcept;

    juce::SharedResourcePointer<SharedLiveAssets> assets;
    juce::String title, unitLabel;
    juce::StringArray freqLabels;

    std::unique_ptr<juce::ParameterAttachment> gainAtt;
    std::unique_ptr<juce::ParameterAttachment> freqAtt;

    float gainDb = 0.0f;
    int freqIdx = 0;

    DragTarget dragTarget = DragTarget::None;
    DragTarget hoverTarget = DragTarget::None;
    float dragStartY = 0.0f;
    float dragStartX = 0.0f;
    float dragStartGain = 0.0f;
    int dragStartFreq = 0;
};

//==============================================================================
// MotionAnimatorPad (Visor 2D estilo Massive X + Dibujo Libre Custom Draw)
//==============================================================================
class MotionAnimatorPad : public juce::Component, private juce::Timer
{
public:
    explicit MotionAnimatorPad (ShangriLiveStudioProcessor& proc);

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    void commitDrawnCurve();
    void clearAllTrails() noexcept;
    void rebuildRadarStaticCache (int w, int h, bool skipOrbits);
    juce::Point<float> trapToShapeNorm (juce::Point<float> pt) const noexcept;
    juce::Point<float> stageRectToTrap (float sx, float sy, juce::Rectangle<float> inner) const noexcept;

    ShangriLiveStudioProcessor& processor;
    std::atomic<float>* pMotionOn = nullptr;
    std::atomic<float>* pMotionMode = nullptr;
    std::atomic<float>* pMotionShape = nullptr;
    std::atomic<float>* pMotionMirror = nullptr;
    std::atomic<float>* pMotionDepthX = nullptr;
    std::atomic<float>* pMotionDepthY = nullptr;
    std::atomic<float>* pMotionStart = nullptr;
    std::atomic<float>* pMotionRev = nullptr;
    std::atomic<float>* pRoom = nullptr;
    std::atomic<float>* pMode = nullptr;
    std::array<std::atomic<float>*, 4> pMotionMic {};
    std::array<std::atomic<float>*, 4> pMicX {}, pMicY {}, pMicGain {};

    static constexpr int TrailLen = 14;
    std::array<std::array<juce::Point<float>, TrailLen>, 4> trails {};
    std::array<int, 4> trailHead {};
    std::array<int, 4> trailCount {};

    float lastPhase = -1.0f;
    int lastShape = -1;
    int lastMode = -1;
    int lastMirror = -1;
    int lastRoom = -1;
    int lastPlugMode = -1;
    bool lastActive = false;
    bool lastPlaying = false;
    bool lastRev = false;
    std::array<float, 4> lastAnimX { -9.0f, -9.0f, -9.0f, -9.0f };
    std::array<float, 4> lastAnimY { -9.0f, -9.0f, -9.0f, -9.0f };
    std::uint8_t lastMicMask = 0;
    float lastDepthX = -1.0f, lastDepthY = -1.0f, lastStartDeg = -1.0f;
    std::array<float, 4> lastMicX { -9.0f, -9.0f, -9.0f, -9.0f };
    std::array<float, 4> lastMicY { -9.0f, -9.0f, -9.0f, -9.0f };
    std::array<float, 4> lastMicGain { -9.0f, -9.0f, -9.0f, -9.0f };

    bool isDrawing = false;
    bool hasSmoothPos = false;
    bool shiftStraightActive = false;
    bool usedStraightLines = false;
    juce::Point<float> smoothDrawPos { 0.0f, 0.0f };
    juce::Point<float> straightAnchor { 0.0f, 0.0f };
    juce::Point<float> straightPreview { 0.0f, 0.0f };
    std::vector<juce::Point<float>> rawDrawPts;

    // Capa estatica pre-horneada 2x del radar (~80% menos GPU a 24 Hz!)
    juce::Image radarStaticCache;
    int  radarCacheW = 0, radarCacheH = 0;
    bool radarCacheDirty = true;
    bool radarCacheSkipOrbits = false;
};

//==============================================================================
// MotionShapeSelector (Grilla Retina de 12 figuras vectoriales + CUSTOM DRAW)
//==============================================================================
class MotionShapeSelector : public juce::Component
{
public:
    explicit MotionShapeSelector (juce::AudioProcessorValueTreeState& apvtsRef);

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getCellRect (int idx) const noexcept;
    int hitTestCell (juce::Point<float> pt) const noexcept;

    std::unique_ptr<juce::ParameterAttachment> shapeAtt;
    int selectedShape = 5;
    int hoveredShape = -1;
};

//==============================================================================
// AnalogVuMeter (Caratula FOH 2x pre-renderizada compartida + pausa isShowing())
//==============================================================================
class AnalogVuMeter : public juce::Component, private juce::Timer
{
public:
    explicit AnalogVuMeter (ShangriLiveStudioProcessor& proc);
    void setShowGainReduction (bool gr) { showGR = gr; lastPaintedNeedle = -1.0f; repaint(); }
    bool isShowingGainReduction() const { return showGR; }

    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;
    ShangriLiveStudioProcessor& processor;
    juce::SharedResourcePointer<SharedLiveAssets> assets;
    float smoothedNeedle = 0.0f;
    float lastPaintedNeedle = -1.0f;
    bool showGR = false;
};

//==============================================================================
// Live4MicStagePad (Opaco + Punteros cacheados + 15 Hz + Estela 360° Motion)
//==============================================================================
class Live4MicStagePad : public juce::Component, private juce::Timer
{
public:
    explicit Live4MicStagePad (ShangriLiveStudioProcessor& proc);
    ~Live4MicStagePad() override;

    void setSnapToCenter (bool snap) { snapToCenter = snap; }
    void setLinkShotguns (bool link) { linkShotguns = link; stageStaticDirty = true; repaint(); }
    bool isShotgunsLinked() const { return linkShotguns; }
    void setShowTipsOverlay (bool show) { showTipsOverlay = show; repaint(); }
    void invalidateStage() { stageStaticDirty = true; repaint(); }
    void setSelectedStand (int idx);
    int getSelectedStand() const { return selectedStand; }
    void centerStand (int idx);

    std::function<void (int)> onSelectedStandChanged;

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    struct VisualSnapshot
    {
        bool roomOn = true, phaseSafe = true, mainStereo = false, motionOn = false;
        int modeIdx = 1, roomIdx = 0, wallsLive = 1, sourceIdx = 0, monitorIdx = 2;
        std::uint8_t soloMask = 0;
        std::uint8_t motionMicMask = 0;
        float pairSpread = 1.0f;
        std::array<float, 4> x {}, y {}, g {};

        bool staticDiffersFrom (const VisualSnapshot& o) const noexcept
        {
            if (roomOn != o.roomOn || phaseSafe != o.phaseSafe || mainStereo != o.mainStereo
                || motionOn != o.motionOn || motionMicMask != o.motionMicMask
                || modeIdx != o.modeIdx || roomIdx != o.roomIdx
                || wallsLive != o.wallsLive || sourceIdx != o.sourceIdx || monitorIdx != o.monitorIdx
                || soloMask != o.soloMask
                || std::abs (pairSpread - o.pairSpread) > 0.001f)
                return true;

            for (size_t i = 0; i < 4; ++i)
            {
                if (std::abs (g[i] - o.g[i]) > 0.001f)
                    return true;
                const bool isAnim = motionOn && (((motionMicMask >> i) & 0x01u) != 0);
                if (! isAnim)
                {
                    if (std::abs (x[i] - o.x[i]) > 0.0005f || std::abs (y[i] - o.y[i]) > 0.0005f)
                        return true;
                }
            }
            return false;
        }

        bool animatedDiffersFrom (const VisualSnapshot& o) const noexcept
        {
            if (! motionOn) return false;
            for (size_t i = 0; i < 4; ++i)
            {
                if (((motionMicMask >> i) & 0x01u) != 0)
                {
                    if (std::abs (x[i] - o.x[i]) > 0.0005f || std::abs (y[i] - o.y[i]) > 0.0005f)
                        return true;
                }
            }
            return false;
        }
    };

    inline float loadP (const std::atomic<float>* ptr) const noexcept
    {
        return ptr != nullptr ? ptr->load (std::memory_order_relaxed) : 0.0f;
    }

    void timerCallback() override;
    VisualSnapshot captureSnapshot() const;
    void beginDragGesture (int standIdx);
    void endDragGesture();
    void getEffectiveMicCoords (int idx, float& outX, float& outY) const noexcept;
    juce::Point<float> coordsToStagePos (float mx, float my, int roomIdx, juce::Rectangle<float> area) const noexcept;
    juce::Point<float> getStandBasePos (int idx, juce::Rectangle<float> area) const;
    float getStandScale (int idx) const;
    float getStandVisualHeight (int idx, float scale) const;
    juce::Rectangle<float> getStandTagRect (int idx, juce::Rectangle<float> area) const;
    int findTargetStand (juce::Point<float> pt, juce::Rectangle<float> area, float& outMinDist, bool preferSelected) const;
    void updateStandFromBasePoint (int idx, juce::Point<float> targetBase, juce::Rectangle<float> area);
    void drawAmpFallback (juce::Graphics& g, float cx, float floorY, int sourceIdx, int monitorIdx, bool mainStereo, float scale, float alpha) const;
    void drawTipsOverlay (juce::Graphics& g, juce::Rectangle<float> area, int sourceIdx) const;
    void drawSingleStand (juce::Graphics& g, int idx, juce::Rectangle<float> area, int roomIdx, bool roomIsOn, bool mainStereo, float pairW, float stageAlpha, bool isAnim,
                          std::array<juce::Rectangle<float>, 4>* placedTags = nullptr, int* placedCount = nullptr) const;
    juce::Rectangle<int> computeAnimatedDirtyRect() const;
    void renderStageStaticScene (juce::Graphics& g, int cw, int ch);
    void rebuildStageStaticCache (int w, int h);
    void invalidateStageStaticCache() noexcept { stageStaticDirty = true; }

    ShangriLiveStudioProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;
    juce::SharedResourcePointer<SharedLiveAssets> assets;

    std::atomic<float>* pRoomOn = nullptr;
    std::atomic<float>* pPhaseAlign = nullptr;
    std::atomic<float>* pMainStereo = nullptr;
    std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pRoom = nullptr;
    std::atomic<float>* pWalls = nullptr;
    std::atomic<float>* pSource = nullptr;
    std::atomic<float>* pMonitorType = nullptr;
    std::atomic<float>* pPairSpread = nullptr;
    std::array<std::atomic<float>*, 4> pMotionMic {};
    std::array<std::atomic<float>*, 4> pMicX {}, pMicY {}, pMicGain {};

    VisualSnapshot lastSnapshot;
    bool snapshotInitialized = false;
    bool snapToCenter = true;
    bool linkShotguns = true;
    bool showTipsOverlay = false;
    bool isDragging = false;
    bool dragGestureActive = false;
    int dragGestureStand = -1;
    bool dragGestureLinked = false;
    int selectedStand = 0;
    int hoveredStand = -1;
    juce::Point<float> dragOffset { 0.0f, 0.0f };
    juce::Point<float> dragStartBase { 0.0f, 0.0f };
    int dragAxisLock = 0; // 0: libre, 1: eje X, 2: eje Y (Shift + arrastre)

    // Capa estatica pre-horneada 2x + dirty-rect (~70% menos GPU con 360 Motion abierto!)
    juce::Image stageStaticCache;
    int stageStaticW = 0, stageStaticH = 0;
    bool stageStaticDirty = true;
    juce::Rectangle<int> prevDynBounds;
    std::array<juce::Rectangle<float>, 4> placedStaticTags {};
    int placedStaticTagCount = 0;
};

//==============================================================================
// ScaledCanvasRoot (Contenedor logico 1260x790 escalable suavemente tipo Safari)
//==============================================================================
class ScaledCanvasRoot : public juce::Component
{
public:
    ScaledCanvasRoot() { setOpaque (true); }
    std::function<void (juce::Graphics&)> onPaint;
    void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
};

class ShangriLiveStudioEditor : public juce::AudioProcessorEditor,
                                private juce::Timer
{
public:
    explicit ShangriLiveStudioEditor (ShangriLiveStudioProcessor&);
    ~ShangriLiveStudioEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void layoutControls();
    void openIRFileChooser();
    void applyFactoryPreset (int idx);
    void rebuildPresetMenu (const juce::String& selectPathOrEmpty = {}, int selectFactoryIdx = -1);
    void syncPresetBoxSelectionOnly (const juce::String& selectPathOrEmpty, int selectFactoryIdx);
    void selectPresetByMenuId (int menuId);
    void stepPreset (int delta);
    void showPresetPackMenu();
    void openSavePresetDialog();
    void openImportPackDialog();
    void updateAbButtonsUI();
    void updateUndoRedoButtonsUI();
    void updateChamberDecayFormatting (int chamberIdx);
    void updateSoloButtonsUI();
    void syncUiPrefsFromState();
    void updateSelectedStandButtonsUI (int selIdx);
    void updateHqModeButtonText();
    void updateEqFreqLabelsForModel (int eqModelIdx);
    void setActiveEqSlot (int slotIdx);
    void updateEqSlotHeaderUI();
    void mirrorEqParamIfLinked (const juce::String& paramSuffix, float plainVal);
    void updateMonitorBoxForSource (int sourceIdx);
    void updateMotionRateLabels (bool syncOn);
    void updateMotionModeUI (int modeIdx);
    void updateMotionMirrorUI (int mirrorIdx);
    void setRightPanelTab (int tabIdx);
    void updateModeVisuals (int modeIdx);
    void setViewMode (LiveViewMode nextMode);
    void updateViewModeButtonsUI();
    void updateRackStageStatusUI();
    void endLinkedShotgunGesture();
    void setupKnob (juce::Slider& slider, juce::Label& label, const juce::String& text,
                    LiveKnobStyle style = LiveKnobStyle::BrushedSteel, int dragSensitivityPx = 350);
    void setupStandKnob (juce::Slider& slider, juce::TextButton& selectBtn, const juce::String& text, int standIdx);
    void setupCombo (juce::ComboBox& box, const juce::StringArray& items, juce::Label& label, const juce::String& text);

    ShangriLiveStudioProcessor& audioProcessor;
    juce::SharedResourcePointer<SharedLiveAssets> assets;
    TouringMetalLookAndFeel metalLAF;
    ScaledCanvasRoot canvasRoot;
    AnalogVuMeter vuMeter;
    Live4MicStagePad roomPad;

    std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pSource = nullptr;
    std::atomic<float>* pRoom = nullptr;
    std::atomic<float>* pRoomOn = nullptr;
    std::array<std::atomic<float>*, 4> pEqSlotOn {};
    std::array<std::atomic<float>*, 4> pEqSlotType {};
    std::atomic<float>* pChamberOn = nullptr;
    std::atomic<float>* pChamberType = nullptr;
    std::atomic<float>* pMotionOn = nullptr;
    std::atomic<float>* pMotionMode = nullptr;
    std::atomic<float>* pMotionMirror = nullptr;
    std::atomic<float>* pMotionSync = nullptr;

    std::unique_ptr<juce::FileChooser> fileChooser;
    LiveViewMode viewMode = LiveViewMode::Studio;
    float lastSavedUiScale = 1.0f;
    float pendingUiScale = 1.0f;
    bool  uiScaleDirty = false;
    bool  isSwitchingViewMode = false;
    bool  lastRoomOnUi = true;
    int   lastRoomIdxUi = -1;
    int rightPanelTab = 0; // 0: ECHO CHAMBERS, 1: 360° MOTION
    int activeEqSlot = 0;  // 0: MAIN, 1: MIC 2 (FOH), 2: MIC 3 (SHOT L), 3: MIC 4 (SHOT R)
    bool isSwitchingEqSlot = false;
    bool syncingShotgunGains = false;
    bool isApplyingPreset = false;
    bool sourcePopupWasActive = false;
    int sourceGraceTicks = 0;
    int linkedShotgunPartnerIdx = -1;
    int lastModeIdx = -1;
    int lastEqModelIdx = -1;
    int lastSourceForMonIdx = -1;
    int lastChamberTypeIdx = -1;
    bool lastCanUndo = false;
    bool lastCanRedo = false;
    int lastAbSlotUi = -1;

    struct PresetEntry
    {
        int menuId = 1;
        bool isFactory = true;
        int factoryIdx = 0;
        juce::String bankName;
        juce::String displayName;
        juce::File file;
    };
    std::vector<PresetEntry> presetEntries;
    int activePresetMenuId = 1;
    bool lastHqBtnState = true;
    std::uint32_t lastStateRevision = 0;
    bool lastMotionSyncState = true;
    int  lastMotionModeIdx = -1;
    int  lastMotionMirrorIdx = -1;
    juce::String lastIrName;

    juce::Label presetLbl;
    LiveMiniIconButton prevPresetBtn { "PrevPreset", LiveMiniIconButton::IconType::Prev };
    juce::ComboBox presetBox;
    LiveMiniIconButton nextPresetBtn { "NextPreset", LiveMiniIconButton::IconType::Next };
    juce::TextButton presetMenuBtn { "PACK" };
    juce::TextButton abABtn    { "A" };
    juce::TextButton abBBtn    { "B" };
    juce::TextButton abCopyBtn { "A>B" };
    LiveMiniIconButton undoBtn { "Undo", LiveMiniIconButton::IconType::Undo };
    LiveMiniIconButton redoBtn { "Redo", LiveMiniIconButton::IconType::Redo };
    juce::ToggleButton monoCheckBtn { "MONO" };
    juce::ToggleButton ioLockBtn    { "IN/OUT LOCK" };
    juce::ToggleButton snapCenterBtn { "SNAP CENTER" };
    juce::ToggleButton link34Btn     { "LINK 3+4" };
    juce::TextButton centerSelBtn    { "CENTER MIC" };
    juce::ToggleButton hqModeBtn     { "MIXING 2x HQ" };
    juce::TextButton tipsBtn         { "i TIPS" };
    juce::TextButton   viewRackBtn   { "RACK" };
    juce::TextButton   viewStudioBtn { "STUDIO" };
    juce::TextButton   viewStageBtn  { "STAGE" };
    juce::ToggleButton rackStageBtn  { "STAGE ON: VENUE" };

    juce::TextButton solo1Btn { "S" }, solo2Btn { "S" }, solo3Btn { "S" }, solo4Btn { "S" };
    juce::TextButton mic1SelBtn, mic2SelBtn, mic3SelBtn, mic4SelBtn;

    juce::ToggleButton phaseAlignBtn { "PHASE SAFE" };
    juce::ToggleButton phaseInvBtn   { "POLARITY INV" };
    juce::ToggleButton liveFxBtn     { "LIVE CONCERT FX" };
    juce::ToggleButton roomDeMudBtn  { "DE-MUD" };
    juce::ToggleButton mainStereoBtn { "CLOSE STEREO" };
    juce::ToggleButton roomOnBtn     { "STAGE ON" };
    juce::ToggleButton chamberOnBtn  { "ON" };
    juce::ToggleButton eqOnBtn       { "EQ ON" };
    juce::ToggleButton compOnBtn     { "COMP ON" };
    juce::ToggleButton compScLinkBtn { "SC LINK" };
    juce::ToggleButton compScFiltBtn { "SC FILTER" };
    juce::ToggleButton parCompOnBtn  { "PAR CRUSH" };
    juce::TextButton vuModeBtn       { "VU: OUT" };
    juce::TextButton loadIRBtn       { "LOAD IR (.WAV)" };
    juce::Label irNameLbl;

    // Pestanas panel derecho (ECHO CHAMBERS <-> 360° MOTION)
    LivePanelTabButton chambersTabBtn { "ECHO CHAMBERS", juce::Colour (0xff5cb8ed) };
    LivePanelTabButton motionTabBtn   { "360 MOTION",    juce::Colour (0xff4ee0b8) };

    // Controles de la pestana 360° MOTION
    juce::ToggleButton motionOnBtn     { "ON" };
    juce::TextButton   motionModeBtn   { "LOCAL" };
    juce::TextButton   motionMic1Btn   { "1" }, motionMic2Btn { "2" }, motionMic3Btn { "3" }, motionMic4Btn { "4" };
    juce::TextButton   motionMirrorBtn { "MIR: X" };
    MotionAnimatorPad   motionPad;
    MotionShapeSelector motionShapeSelector;
    juce::ToggleButton motionRevBtn    { "REV" };
    juce::ToggleButton motionRetrigBtn { "RETRIG" };
    juce::ToggleButton motionSyncBtn   { "SYNC" };
    juce::ComboBox     motionRateBox;
    juce::Slider       motionDepthXSlider, motionDepthYSlider, motionStartSlider;
    juce::Label        motionDepthXLbl, motionDepthYLbl, motionStartLbl;

    UserComboBox sourceBox;
    juce::ComboBox modeBox, chainBox, liveFxModeBox, liveFxToneBox, monitorBox, roomBox, wallsBox, eqTubeBox, chamberBox;
    juce::ComboBox eqTypeBox, compBox, parRouteBox;
    juce::Label modeLbl, chainLbl, liveFxModeLbl, liveFxToneLbl, sourceLbl, monitorLbl, roomLbl, wallsLbl, eqTubeLbl, chamberLbl;
    juce::Label eqTypeLbl, compLbl, parRouteLbl;

    // Selector de canal EQ por microfono (MAIN | 2:FOH | 3:SH L | 4:SH R) con micro-LED independiente
    LivePanelTabButton eqSlotMainBtn { "MAIN",   juce::Colour (0xff5cb8ed) };
    LivePanelTabButton eqSlotMic2Btn { "2:FOH",  juce::Colour (0xfff2a65a) };
    LivePanelTabButton eqSlotMic3Btn { "3:SH L", juce::Colour (0xff4ee0b8) };
    LivePanelTabButton eqSlotMic4Btn { "4:SH R", juce::Colour (0xffdbe8f5) };
    juce::Label        eqSlotInfoLbl;

    // Hardware FOH Console EQ (HPF + 3 Perillas Concentricas Dobles de 5 frecuencias — 0 Menus!)
    LiveAnalogHpfKnob        eqHpfKnob;
    LiveDualConcentricEqKnob eqLowDualKnob;
    LiveDualConcentricEqKnob eqMidDualKnob;
    LiveDualConcentricEqKnob eqHighDualKnob;

    juce::Slider liveFxTimeSlider, liveFxMixSlider, inGainSlider, driveSlider;
    juce::Slider mic1GainSlider, mic2GainSlider, mic3GainSlider, mic4GainSlider;
    juce::Slider pairWidthSlider, stageAttackSlider, airTailSlider;
    juce::Slider chMixSlider, chDecaySlider, chPreSlider, chWidthSlider;
    juce::Slider compThreshSlider, compMixSlider, parAmtSlider, outGainSlider;

    juce::Label liveFxTimeLbl, liveFxMixLbl, inGainLbl, driveLbl;
    juce::Label pairWidthLbl, stageAttackLbl, airTailLbl;
    juce::Label chMixLbl, chDecayLbl, chPreLbl, chWidthLbl;
    juce::Label compThreshLbl, compMixLbl, parAmtLbl, outGainLbl;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<ButtonAtt> phaseAlignAtt, phaseInvAtt, hqModeAtt, liveFxAtt, roomDeMudAtt, mainStereoAtt, roomOnAtt, chamberOnAtt;
    std::unique_ptr<ButtonAtt> eqOnAtt, compOnAtt, compScLinkAtt, compScFiltAtt, parCompOnAtt;
    std::unique_ptr<ButtonAtt> motionOnAtt, motionMic1Att, motionMic2Att, motionMic3Att, motionMic4Att;
    std::unique_ptr<ButtonAtt> motionRevAtt, motionRetrigAtt, motionSyncAtt;
    std::unique_ptr<ComboAtt>  modeAtt, chainAtt, liveFxModeAtt, liveFxToneAtt, sourceAtt, monitorAtt, roomAtt, wallsAtt, eqTubeAtt, chamberAtt;
    std::unique_ptr<ComboAtt>  eqTypeAtt, compAtt, parRouteAtt, motionRateAtt;
    std::unique_ptr<SliderAtt> liveFxTimeAtt, liveFxMixAtt, inGainAtt, driveAtt;
    std::unique_ptr<SliderAtt> mic1GainAtt, mic2GainAtt, mic3GainAtt, mic4GainAtt;
    std::unique_ptr<SliderAtt> pairWidthAtt, stageAttackAtt, airTailAtt;
    std::unique_ptr<SliderAtt> chMixAtt, chDecayAtt, chPreAtt, chWidthAtt;
    std::unique_ptr<SliderAtt> compThreshAtt, compMixAtt, parAmtAtt, outGainAtt;
    std::unique_ptr<SliderAtt> motionDepthXAtt, motionDepthYAtt, motionStartAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShangriLiveStudioEditor)
};
