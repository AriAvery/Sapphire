#pragma once

#include "EventDefs.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

namespace Sapphire::Event
{
  // Resolve the handler AND the scene. The same script can put a trade window,
  // a directed shot and a normal conversation in three consecutive scenes.
  inline bool usesSceneCamera( uint32_t handler, uint16_t scene )
  {
    using Key = std::pair< uint32_t, uint16_t >;
    static constexpr Key cameras[] = {
#include "CameraScenes.inc"
    };

    switch( handler >> 16 )
    {
      case 0x0001: // Quest
      case 0x000B: // CustomTalk
      case 0x8006: // QuestBattleDirector
        return std::binary_search( std::begin( cameras ), std::end( cameras ), Key{ handler, scene } );
      case 0x0002: // Warp pre/post transport movies
        return scene == 1000 || scene == 1001;
      case 0x0013: // City opening, before the tutorial prompts
        return scene == 0 && handler >= 0x130001 && handler <= 0x130003;
      case 0x8003: // InstanceContentDirector. Scene 1 is also used for setup without a movie.
        return scene == 3 || scene == 4 || scene == 6;
      case 0x8004: // PublicContentDirector
        return scene == 3;
      default:
        return false;
    }
  }

  inline uint32_t sceneFlags( uint32_t handler, uint16_t scene, uint32_t requested )
  {
    // These three 3.3 transitions retain the cinematic mask across a fade
    // or skip even though the next function does not issue a camera command.
    if( ( handler == 67153 && scene == 10 ) || ( handler == 0x80060032 && scene == 7 ) ||
        ( handler == 0x8006006B && scene == 5 ) )
      return requested | SET_BASE | HIDE_HOTBAR;

    // Way Down in the Hole uses the same terrain as the overworld
    // challenge marker. Hide any client-side event props during its movies.
    if( handler == 0x80060012 && ( scene == 1 || scene == 10 ) )
      requested |= INVIS_EOBJ;

    // The old setup template forced both HUD locks and disabled emote
    // cancellation. The 3.3 director uses INVIS_AOE in their place.
    if( ( handler >> 16 ) == 0x8003 )
    {
      if( scene == 1 && requested == 0x0753A401u )
        return handler == 0x80032716 ? 0x08502401u : 0x0853A401u;
      if( scene == 3 )
        return requested | 0x08502403u;
    }

    // These transitions already specify their own camera and visibility.
    if( handler == 65575 && scene == 4 )
      return requested | 0x00402c02u;
    if( handler >= 0x130001 && handler <= 0x130003 && scene == 0 )
      return requested | 0x004bac05u;
    if( handler == 0xb0094 && scene == 3 )
      return requested | 0xf8482ef1u;

    if( !usesSceneCamera( handler, scene ) )
    {
      // Conversations hide the hotbar. Interface scenes also suppress
      // default camera movement. Battle prompts and crafting own their HUD.
      switch( handler >> 16 )
      {
        case 0x0001:
        case 0x0002:
        case 0x0009:
        case 0x000B:
        case 0x0012:
        case 0x0018:
        case 0x001C:
          return requested | HIDE_HOTBAR;
        case 0x0004:
        case 0x0005:
        case 0x000F:
        case 0x0013:
        case 0x0016:
        case 0x001D:
          return requested | NO_DEFAULT_CAMERA | HIDE_HOTBAR;
        default:
          return requested;
      }
    }

    // Apply just presentation and cutscene state. Preserve each script's
    // choices about props, NPCs, audio, combat restrictions and skipping.
    constexpr uint32_t presentation = NO_DEFAULT_CAMERA | FADE_OUT | CONDITION_CUTSCENE | HIDE_UI | HIDE_HOTBAR |
                                      INVIS_OTHER_PC | INVIS_PARTY_PC | INVIS_ALLIANCE_PC |
                                      INVIS_PARTY_BUDDY | INVIS_ALLIANCE_BUDDY | INVIS_COMPANION;
    // Pfarmurl and Lewin speak before the client fades out for the movie.
    if( ( handler == 65792 && scene == 18 ) || ( handler == 65983 && scene == 21 ) )
      return requested | ( presentation & ~FADE_OUT );

    // Papashan's turn-in creates its own Lilira, attendant and guards.
    if( handler == 66086 && scene == 6 )
      return requested | presentation | INVIS_ENPC;

    return requested | presentation;
  }
}
