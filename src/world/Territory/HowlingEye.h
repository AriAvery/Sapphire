#pragma once

#include <cstdint>

namespace Sapphire::World::HowlingEye
{
  constexpr uint32_t FirstMonolith = 4246138;
  constexpr unsigned Pillars = 4;
  constexpr unsigned Sections = 3;
  constexpr unsigned MonolithHp = 8210;

  constexpr unsigned sectionsRemaining( unsigned hp )
  {
    if( hp >= MonolithHp )
      return Sections;
    return ( Sections * hp + MonolithHp - 1 ) / MonolithHp;
  }

  // m0092b0001. BNpcState rows 26..29 remove the top, middle and base
  // in order. Both Create and live changes must describe the same stack.
  constexpr uint8_t modelState( unsigned hp )
  {
    return static_cast< uint8_t >( 26 + Sections - sectionsRemaining( hp ) );
  }

  // Typical damage to monoliths in archived Normal fights. Featherlance is estimated.
  constexpr unsigned pillarDamage( uint32_t actionId )
  {
    switch( actionId )
    {
      case 656: return 991; // Friction
      case 657: return 752; // Downburst
      case 658: return 743; // Wicked Wheel
      case 659: return 755; // Slipstream
      case 665: return 745; // Featherlance
      case 667: return 755; // Mistral Song
      default: return 0;
    }
  }

  // Estimated level-44 tuning. Losing the last few stones is much more
  // dangerous. Keep the hit in the ordinary damage and mitigation path.
  constexpr unsigned blastPotency( unsigned remaining )
  {
    const unsigned lost = remaining < Pillars * Sections ? Pillars * Sections - remaining : 0;
    const unsigned protection = remaining + 1;
    return 1000 + 10 * lost + 230 * lost / ( protection * protection );
  }
}
