#include "expression_poc/ExpressionPadModel.h"
#include "expression_poc/ExpressionSynth.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using Catch::Approx;
using leeos::poc::CaptureState;
using leeos::poc::ExpressionPadModel;
using leeos::poc::ExpressionSynth;
using leeos::poc::PadZone;
using leeos::poc::ReleaseMode;

TEST_CASE("ExpressionPadModel starts idle at neutral center", "[expression_poc]")
{
    ExpressionPadModel model;

    REQUIRE(model.getCaptureState() == CaptureState::Idle);
    REQUIRE(model.getReleaseMode() == ReleaseMode::Spring);
    REQUIRE_FALSE(model.isSoundOn());
    REQUIRE(model.getX() == Approx(0.0f));
    REQUIRE(model.getY() == Approx(0.0f));

    const auto out = model.computeOutputs();
    REQUIRE(out.volume == Approx(1.0f));
    REQUIRE(out.axisB == Approx(0.5f));
    REQUIRE(out.diagonalC == Approx(0.0f));
    REQUIRE(out.zone == PadZone::Center);
}

TEST_CASE("ExpressionPadModel ignores pointer deltas while Idle and accumulates while Captured", "[expression_poc]")
{
    ExpressionPadModel model;
    model.setSensitivity(0.01f);

    model.applyPointerDelta(50.0f, -50.0f);
    REQUIRE(model.getX() == Approx(0.0f));
    REQUIRE(model.getY() == Approx(0.0f));

    model.toggleCapture();
    REQUIRE(model.getCaptureState() == CaptureState::Captured);

    // Screen dy < 0 (moving mouse up) increases expression Y.
    model.applyPointerDelta(25.0f, -40.0f);
    REQUIRE(model.getX() == Approx(0.25f));
    REQUIRE(model.getY() == Approx(0.40f));

    // Clamps to [-1, +1] so motion does not wrap or overflow.
    model.applyPointerDelta(500.0f, -500.0f);
    REQUIRE(model.getX() == Approx(1.0f));
    REQUIRE(model.getY() == Approx(1.0f));

    model.applyPointerDelta(-1000.0f, 1000.0f);
    REQUIRE(model.getX() == Approx(-1.0f));
    REQUIRE(model.getY() == Approx(-1.0f));
}

TEST_CASE("ExpressionPadModel 3-way axis semantics and cardinal deadzone", "[expression_poc]")
{
    ExpressionPadModel model;
    model.setDeadzone(0.15f);

    SECTION("Pure horizontal sweep stays audible at unity volume with zero Diagonal C")
    {
        model.setPosition(-1.0f, 0.0f);
        auto left = model.computeOutputs();
        REQUIRE(left.zone == PadZone::Horizontal);
        REQUIRE(left.volume == Approx(1.0f));
        REQUIRE(left.axisB == Approx(0.0f));
        REQUIRE(left.diagonalC == Approx(0.0f));

        model.setPosition(1.0f, 0.0f);
        auto right = model.computeOutputs();
        REQUIRE(right.zone == PadZone::Horizontal);
        REQUIRE(right.volume == Approx(1.0f));
        REQUIRE(right.axisB == Approx(1.0f));
        REQUIRE(right.diagonalC == Approx(0.0f));
    }

    SECTION("Pure vertical sweep modulates volume with zero Diagonal C")
    {
        model.setPosition(0.0f, 1.0f);
        auto top = model.computeOutputs();
        REQUIRE(top.zone == PadZone::Vertical);
        REQUIRE(top.volume == Approx(ExpressionPadModel::kMaxBoost));
        REQUIRE(top.diagonalC == Approx(0.0f));

        model.setPosition(0.0f, -0.5f);
        auto midDown = model.computeOutputs();
        REQUIRE(midDown.zone == PadZone::Vertical);
        REQUIRE(midDown.volume > ExpressionPadModel::kVolumeFloor);
        REQUIRE(midDown.volume < 1.0f);
        REQUIRE(midDown.diagonalC == Approx(0.0f));

        model.setPosition(0.0f, -1.0f);
        auto bottom = model.computeOutputs();
        REQUIRE(bottom.zone == PadZone::Vertical);
        REQUIRE(bottom.volume == Approx(0.0f));
        REQUIRE(bottom.diagonalC == Approx(0.0f));
    }

    SECTION("Diagonal quadrants bloom Diagonal C smoothly to 1.0 at corners")
    {
        model.setPosition(0.5f, 0.5f);
        auto midDiag = model.computeOutputs();
        REQUIRE(midDiag.zone == PadZone::Diagonal);
        REQUIRE(midDiag.diagonalC > 0.0f);
        REQUIRE(midDiag.diagonalC < 1.0f);

        model.setPosition(-1.0f, 1.0f);
        auto corner = model.computeOutputs();
        REQUIRE(corner.zone == PadZone::Diagonal);
        REQUIRE(corner.diagonalC == Approx(1.0f));
    }
}

TEST_CASE("ExpressionPadModel Spring vs Latch on Escape release", "[expression_poc]")
{
    ExpressionPadModel model;
    model.setCaptureState(CaptureState::Captured);
    model.setPosition(0.6f, -0.4f);

    // Default Spring mode resets to neutral center on Escape.
    model.releaseEscape();
    REQUIRE(model.getCaptureState() == CaptureState::Idle);
    REQUIRE(model.getX() == Approx(0.0f));
    REQUIRE(model.getY() == Approx(0.0f));

    // Latch mode preserves position on Escape.
    model.setReleaseMode(ReleaseMode::Latch);
    model.setCaptureState(CaptureState::Captured);
    model.setPosition(0.6f, -0.4f);
    model.releaseEscape();
    REQUIRE(model.getCaptureState() == CaptureState::Idle);
    REQUIRE(model.getX() == Approx(0.6f));
    REQUIRE(model.getY() == Approx(-0.4f));
}

TEST_CASE("ExpressionSynth produces finite smoothed audio and responds to all three axes", "[expression_poc]")
{
    ExpressionSynth synth;
    synth.prepare(48000.0);

    // Sound off stays silent.
    float maxSilent = 0.0f;
    for (int i = 0; i < 256; ++i)
        maxSilent = std::max(maxSilent, std::abs(synth.processSample(false, 1.0f, 0.5f, 0.0f)));
    REQUIRE(maxSilent == Approx(0.0f));

    auto measureRms = [](float volume, float axisB, float diagonalC) {
        ExpressionSynth s;
        s.prepare(48000.0);
        // Warm up smoothers (~100 ms).
        for (int i = 0; i < 4800; ++i)
            (void)s.processSample(true, volume, axisB, diagonalC);

        double sumSq = 0.0;
        constexpr int kFrames = 2400;
        for (int i = 0; i < kFrames; ++i)
        {
            const float sample = s.processSample(true, volume, axisB, diagonalC);
            REQUIRE(std::isfinite(sample));
            sumSq += static_cast<double>(sample) * static_cast<double>(sample);
        }
        return std::sqrt(sumSq / static_cast<double>(kFrames));
    };

    const double rmsNeutral = measureRms(1.0f, 0.5f, 0.0f);
    const double rmsBoosted = measureRms(1.5f, 0.5f, 0.0f);
    const double rmsMuted = measureRms(0.0f, 0.5f, 0.0f);
    const double rmsBright = measureRms(1.0f, 1.0f, 0.0f);
    const double rmsDriven = measureRms(1.0f, 0.5f, 1.0f);

    REQUIRE(rmsMuted < 1.0e-4);
    REQUIRE(rmsBoosted > rmsNeutral);
    REQUIRE(rmsBright > measureRms(1.0f, 0.0f, 0.0f));
    REQUIRE(rmsDriven > rmsNeutral);
}
