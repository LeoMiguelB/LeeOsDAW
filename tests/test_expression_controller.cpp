#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "model/ExpressionController.h"
#include "model/ModalInputRouter.h"

#include <cmath>
#include <vector>

using namespace leeos;

TEST_CASE("ExpressionController pure 2D mapping and cardinal deadzone", "[expression]")
{
    ExpressionController expr;
    REQUIRE_FALSE(expr.isCaptured());

    SECTION("Deltas are ignored when not captured")
    {
        expr.applyDelta(100.0f, -100.0f);
        REQUIRE(expr.x() == Catch::Approx(0.0f));
        REQUIRE(expr.y() == Catch::Approx(0.0f));
    }

    SECTION("Neutral center is unity gain with zero B and C")
    {
        expr.setCaptured(true);
        const auto out = expr.evaluate();
        REQUIRE(out.zone == ExpressionZone::Neutral);
        REQUIRE(out.volumeGain == Catch::Approx(1.0f));
        REQUIRE(out.volumeDb == Catch::Approx(0.0f));
        REQUIRE(out.axisB == Catch::Approx(0.0f));
        REQUIRE(out.axisC == Catch::Approx(0.0f));
    }

    SECTION("Pure vertical sweep modulates volume and keeps axisC at zero")
    {
        expr.setCaptured(true);
        expr.setPosition(0.0f, 1.0f);
        const auto up = expr.evaluate();
        REQUIRE(up.zone == ExpressionZone::Vertical);
        REQUIRE(up.volumeDb == Catch::Approx(ExpressionController::kMaxBoostDb).margin(0.05f));
        REQUIRE(up.volumeGain > 1.9f);
        REQUIRE(up.axisB == Catch::Approx(0.0f));
        REQUIRE(up.axisC == Catch::Approx(0.0f));

        expr.setPosition(0.0f, -0.5f);
        const auto down = expr.evaluate();
        REQUIRE(down.zone == ExpressionZone::Vertical);
        REQUIRE(down.volumeGain > 0.0f);
        REQUIRE(down.volumeGain < 1.0f);
        REQUIRE(down.axisC == Catch::Approx(0.0f));

        expr.setPosition(0.0f, -1.0f);
        const auto mute = expr.evaluate();
        REQUIRE(mute.volumeGain == Catch::Approx(0.0f));
        REQUIRE(mute.axisC == Catch::Approx(0.0f));
    }

    SECTION("Pure horizontal sweep stays audible at unity gain and keeps axisC at zero")
    {
        expr.setCaptured(true);
        expr.setPosition(1.0f, 0.0f);
        const auto right = expr.evaluate();
        REQUIRE(right.zone == ExpressionZone::Horizontal);
        REQUIRE(right.volumeGain == Catch::Approx(1.0f));
        REQUIRE(right.axisB == Catch::Approx(1.0f));
        REQUIRE(right.axisC == Catch::Approx(0.0f));

        expr.setPosition(-1.0f, 0.0f);
        const auto left = expr.evaluate();
        REQUIRE(left.zone == ExpressionZone::Horizontal);
        REQUIRE(left.volumeGain == Catch::Approx(1.0f));
        REQUIRE(left.axisB == Catch::Approx(-1.0f));
        REQUIRE(left.axisC == Catch::Approx(0.0f));
    }

    SECTION("Diagonal sweep blooms axisC smoothly")
    {
        expr.setCaptured(true);
        expr.setPosition(0.6f, 0.6f);
        const auto diag = expr.evaluate();
        REQUIRE(diag.zone == ExpressionZone::Diagonal);
        REQUIRE(diag.axisC > 0.0f);
        REQUIRE(diag.axisC <= 1.0f);
        REQUIRE(diag.axisB > 0.0f);
        REQUIRE(diag.volumeGain > 1.0f);
    }

    SECTION("Spring returns to center while Latch holds position")
    {
        expr.setReleaseMode(ExpressionReleaseMode::Spring);
        expr.setCaptured(true);
        expr.setPosition(0.5f, 0.5f);
        expr.forceRelease();
        REQUIRE_FALSE(expr.isCaptured());
        REQUIRE(expr.x() == Catch::Approx(0.0f));
        REQUIRE(expr.y() == Catch::Approx(0.0f));

        expr.setReleaseMode(ExpressionReleaseMode::Latch);
        expr.setCaptured(true);
        expr.setPosition(0.5f, -0.4f);
        expr.forceRelease();
        REQUIRE_FALSE(expr.isCaptured());
        REQUIRE(expr.x() == Catch::Approx(0.5f));
        REQUIRE(expr.y() == Catch::Approx(-0.4f));
    }
}

TEST_CASE("ModalInputRouter PLAY mode expression capture lifecycle", "[expression][modal]")
{
    ModalInputRouter router;
    GridContext ctx;
    std::vector<ProjectCommand> cmds;

    // Enter PLAY mode
    router.togglePlayQwerty(cmds);
    REQUIRE(router.mode() == InputMode::PlayQwerty);
    REQUIRE_FALSE(router.expressionController().isCaptured());

    // Toggle capture ON with Ctrl+E
    KeyInput ctrlE;
    ctrlE.ctrl = true;
    ctrlE.ch = 'e';
    router.handleKey(ctrlE, ctx);
    REQUIRE(router.expressionController().isCaptured());

    // Toggle release mode with Ctrl+L
    KeyInput ctrlL;
    ctrlL.ctrl = true;
    ctrlL.ch = 'l';
    router.handleKey(ctrlL, ctx);
    REQUIRE(router.expressionController().releaseMode() == ExpressionReleaseMode::Latch);

    // Esc always releases capture immediately and exits PLAY mode
    KeyInput esc;
    esc.isEscape = true;
    router.handleKey(esc, ctx);
    REQUIRE_FALSE(router.expressionController().isCaptured());
    REQUIRE(router.mode() == InputMode::Normal);
}

TEST_CASE("AudioEngine applies smoothed SetExpressionState without non-finite samples", "[expression][audio]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 256);

    AudioCommand cmd;
    cmd.type = AudioCommandType::SetExpressionState;
    cmd.boolValue1 = true;
    cmd.floatValue1 = 1.5f;  // volumeGain
    cmd.floatValue2 = -0.5f; // axisB
    cmd.doubleValue = 0.75;  // axisC
    REQUIRE(engine.commandQueue().tryPush(cmd));

    std::vector<float> outL(256, 0.0f);
    std::vector<float> outR(256, 0.0f);
    engine.processBlock(outL.data(), outR.data(), 256);

    REQUIRE(engine.expressionActive());
    REQUIRE(engine.expressionVolumeGain() > 1.0f);
    REQUIRE(engine.expressionAxisB() < 0.0f);
    REQUIRE(engine.expressionAxisC() > 0.0f);

    for (int i = 0; i < 256; ++i)
    {
        REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
    }

    // Disengage returns smoothly toward neutral
    cmd.boolValue1 = false;
    REQUIRE(engine.commandQueue().tryPush(cmd));
    engine.processBlock(outL.data(), outR.data(), 256);
    REQUIRE_FALSE(engine.expressionActive());
}
