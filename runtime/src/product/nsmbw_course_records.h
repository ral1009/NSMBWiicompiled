#pragma once

#include <cstdint>

// Per-course deaths and best times, per save file, saved in the user-data folder
// (nsmbw_course_records.cpp), and their rows on the world map.
namespace nsmbw_course_records {
// Draws the world map rows under the lives box. Call from the ImGui frame.
void DrawMap() noexcept;
} // namespace nsmbw_course_records

// Game thread.
extern "C" void NsmbwCourseRecordDeath();                 // a life lost in the course being played
extern "C" void NsmbwCourseRecordGoal(uint32_t frames);   // the level timer stopped at the goal pole
extern "C" void NsmbwCourseRecordsMapTick();              // every frame: the map guide's course and box
