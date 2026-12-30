#pragma once

#include <ecscope/graphics/renderer2d.hpp>

#include <gtest/gtest.h>

#include "support/drawing_test.hpp"
#include <memory>
#include <utility>

namespace ecscope::tests {

// Gives each test a hidden window with its Renderer2D.
class Renderer2DFixture : public DrawingTest {
protected:
    using DrawingTest::DrawingTest;

    void SetUp() override {
        DrawingTest::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        auto created = graphics::Renderer2D::create(shared_device());
        ASSERT_TRUE(created.is_ok()) << created.unwrap_err().message;
        renderer_ = std::move(created).unwrap();
    }
    void TearDown() override {
        renderer_.reset();
        DrawingTest::TearDown();
    }

    graphics::Renderer2D& renderer() { return *renderer_; }
    const std::shared_ptr<graphics::Renderer2D>& shared_renderer() { return renderer_; }

private:
    std::shared_ptr<graphics::Renderer2D> renderer_;
};

}  // namespace ecscope::tests
