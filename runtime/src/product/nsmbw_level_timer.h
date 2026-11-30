#pragma once

// Level timer (F10 > Gameplay > "Level timer"; nsmbw_level_timer.cpp). The count itself runs on the
// game thread (projects/nsmbw/native/nsmbw_practice.cpp).
namespace nsmbw_level_timer {
// Draws the time in a course while the option is on. Call from the ImGui frame.
void Draw() noexcept;
// Whether Draw shows the timer this frame (the death counter moves up a line when it does).
bool Shown() noexcept;
}

// nsmbw_practice.cpp
extern "C" bool NsmbwInNormalCourse();
extern "C" void NsmbwRequestCourseRestart();
