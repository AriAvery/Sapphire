#pragma once

#include <cstdint>
#include <iterator>

namespace Sapphire::World
{
  // 3.3 InstanceContent -> Cutscene rows for director scene 3. Entry and
  // victory IDs are not consecutive (e.g. Toto-Rak, Urth's Fount, the Aery).
  // Keep the post-exit quest scenes separate from the in-duty endings.
  constexpr uint32_t dutyVictoryMovie( uint32_t contentId )
  {
    constexpr uint16_t dungeons[] = {
      173,  27, 179, 176, 318, 171, 182, 185, 306, 303, // 1-10
      300, 312, 315, 309, 277, 123, 407, 421, 424, 501, // 11-20
      498, 495, 567, 579, 570, 652, 649, 655, 740, 744, // 21-30
      925, 737, 930, 922, 933, 914, 917, 927, 919, 1071, // 31-40
      1068, 1117, 1114, 1240, 1243                      // 41-45
    };
    constexpr uint16_t trials[] = {
      87, 245, 253, 364, 368, 366, 263, 396, 400, 398, // 20001-20010
      402, 515, 404, 0, 0, 0, 525, 527, 504, 505,      // 20014-16 are special event slots
      513, 562, 564, 642, 644, 646, 672, 746, 778, 768, // 20021-20030
      1016, 1018, 1015, 1025, 978, 1073, 1119, 1166, 1226, 1228
    };

    if( contentId >= 1 && contentId <= std::size( dungeons ) )
      return dungeons[ contentId - 1 ];
    if( contentId >= 20001 && contentId < 20001 + std::size( trials ) )
      return trials[ contentId - 20001 ];
    return 0;
  }
}
