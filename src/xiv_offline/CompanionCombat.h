#pragma once

#include <algorithm>
#include <initializer_list>
#include <map>
#include <vector>
#include <Exd/ExdData.h>
#include <Service.h>
#include <Util/Util.h>
#include "Action/Action.h"
#include "Action/NpcTiming.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Math/CalcStats.h"
#include "StatusEffect/StatusEffect.h"
#include "Action/Job/Arcanist.h"

namespace Sapphire::World::CompanionCombat
{
  using Recasts = std::map< uint8_t, uint64_t >;

  inline bool ready( Entity::Player& player, uint16_t id, const Recasts& recasts, uint64_t tickCount )
  {
    auto pRow = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( id );
    if( !pRow )
      return false;
    const auto& data = pRow->data();
    const auto recast = recasts.find( data.RecastGroup );
    if( data.Level > player.getEffectiveLevel() || ( recast != recasts.end() && tickCount < recast->second ) ||
        ( data.ComboParent && data.ComboParent != player.getLastComboActionId() ) )
      return false;

    // Avoid selecting an unaffordable skill over a usable fallback. The
    // normal action checks still validate and consume resources on execution.
    if( id == 3581 )
      return !player.hasStatusEffect( 808 ) && Action::Arcanist::spend( player, 807, false );
    if( id == 3582 )
      return player.hasStatusEffect( 808 );
    if( id == 186 && player.hasStatusEffect( 166 ) )
      return true;
    switch( static_cast< Common::ActionPrimaryCostType >( data.CostType ) )
    {
      case Common::ActionPrimaryCostType::StatusEffect:
        return data.CostValue != 304 || Action::Arcanist::spend( player, 304, false );
      case Common::ActionPrimaryCostType::TacticsPoints:
      case Common::ActionPrimaryCostType::TacticsPoints1:
        return player.getTp() >= data.CostValue;
      case Common::ActionPrimaryCostType::MagicPoints:
      {
        const auto modifier = static_cast< Common::ParamModifier >(
          static_cast< uint16_t >( Common::ParamModifier::ElementalNoneMpCostPercent ) + data.Element );
        return player.getMp() >= static_cast< uint32_t >(
          Math::CalcStats::calculateMpCost( player, id == 3579 && player.hasStatusEffect( 808 ) ? 2 : data.CostValue ) *
          player.getModifier( modifier ) );
      }
      default:
        return true;
    }
  }

  inline uint16_t cleanseAction( Common::ClassJob job )
  {
    using Common::ClassJob;
    switch( job )
    {
      case ClassJob::Conjurer:
      case ClassJob::Whitemage:
        return 126; // Esuna
      case ClassJob::Scholar:
        return 187; // Leeches
      case ClassJob::Astrologian:
        return 3602; // Exalted Detriment
      default:
        return 0;
    }
  }

  inline uint16_t interruptAction( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts, uint64_t tick )
  {
    const auto pCast = enemy.getCurrentAction();
    if( enemy.getRank() || !pCast || pCast->isInterrupted() || !pCast->getCastTimeRest() ||
        Action::resistsCastControl( pCast->getId(), enemy.getTerritoryTypeId() ) )
      return 0;

    using Common::ClassJob;
    uint16_t id = 0;
    switch( player.getClass() )
    {
      case ClassJob::Gladiator:
      case ClassJob::Paladin:
        id = 16; // Shield Bash
        break;
      case ClassJob::Marauder:
      case ClassJob::Warrior:
        id = 39; // Brutal Swing
        break;
      case ClassJob::Lancer:
      case ClassJob::Dragoon:
        id = 82; // Leg Sweep
        break;
      case ClassJob::Archer:
      case ClassJob::Bard:
        id = 109; // Blunt Arrow
        break;
      default:
        return 0;
    }
    return ready( player, id, recasts, tick ) ? id : 0;
  }

  inline bool needsRefresh( Entity::Chara& target, uint32_t sourceId, uint16_t status )
  {
    for( const auto& [ slot, pEffect ] : target.getStatusEffectMap() )
    {
      if( pEffect->getId() == status && pEffect->getSrcActorId() == sourceId )
        return pEffect->getDuration() && pEffect->getStartTimeMs() + pEffect->getDuration() <= Common::Util::getTimeMs() + 2500;
    }
    return true;
  }

  inline uint16_t selectAreaAttack( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts,
                                    uint64_t tickCount, uint64_t& targetId )
  {
    using Common::ClassJob;
    uint16_t id = 0;
    bool self = false;
    switch( player.getClass() )
    {
      case ClassJob::Gladiator:
      case ClassJob::Paladin:
        id = 23;// Circle of Scorn
        self = true;
        break;
      case ClassJob::Marauder:
      case ClassJob::Warrior:
        id = 41;// Overpower
        break;
      case ClassJob::Darkknight:
        id = 3621;// Unleash
        self = true;
        break;
      case ClassJob::Lancer:
      case ClassJob::Dragoon:
        id = 86;// Doom Spike
        break;
      case ClassJob::Archer:
      case ClassJob::Bard:
        id = player.getLevel() >= 50 ? 111 : 106;// Wide Volley or Quick Nock
        break;
      case ClassJob::Machinist:
        id = player.getLevel() >= 46 ? 2871 : 2870;// Grenado Shot or Spread Shot
        break;
      case ClassJob::Whitemage:
        id = 139;// Holy
        self = true;
        break;
      case ClassJob::Astrologian:
        id = 3615;// Gravity
        break;
      case ClassJob::Thaumaturge:
      case ClassJob::Blackmage:
        id = 147;// Fire II
        break;
      default:
        return 0;
    }
    if( !ready( player, id, recasts, tickCount ) )
      return 0;

    // Use the same target snapshot as the real action. Do not spend a
    // recast on a distant pack or on enemies outside a line or cone.
    Action::Action preview( player.getAsChara(), id, 0 );
    const auto target = self ? player.getId() : enemy.getId();
    preview.setTargetId( target );
    preview.setPos( self ? player.getPos() : enemy.getPos() );
    preview.setRot( player.getRot() );
    if( !preview.init() )
      return 0;
    if( preview.getActionData()->data().CostType == static_cast< uint8_t >( Common::ActionPrimaryCostType::MagicPoints ) &&
        player.getMp() * 3 < player.getMaxMp() )
      return 0;
    std::vector< Entity::CharaPtr > hits;
    preview.snapshotAffectedActors( hits );
    if( hits.size() < 3 || std::none_of( hits.begin(), hits.end(), [&]( const auto& pHit ) { return pHit.get() == &enemy; } ) )
      return 0;
    targetId = target;
    return id;
  }

  inline uint16_t selectAttack( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts, uint64_t tickCount )
  {
    using Common::ClassJob;
    const auto job = player.getClass();
    const auto available = [&]( uint16_t id ) { return ready( player, id, recasts, tickCount ); };
    const auto firstReady = [&]( std::initializer_list< uint16_t > actions ) -> uint16_t {
      for( auto id : actions )
      {
        if( id && available( id ) )
          return id;
      }
      return 0;
    };
    const auto refresh = [&]( uint16_t status ) { return needsRefresh( enemy, player.getId(), status ); };
    const auto buff = [&]( uint16_t status ) { return needsRefresh( player, player.getId(), status ); };
    const bool finishing = enemy.getHp() * 5ull < enemy.getMaxHp();
    const bool lowMp = player.getMp() * 4 < player.getMaxMp();

    switch( job )
    {
      case ClassJob::Gladiator:
      case ClassJob::Paladin:
        // Fast Blade, Savage Blade, Rage of Halone. Weave Spirits Within.
        if( job == ClassJob::Paladin && available( 29 ) && !available( 9 ) )
          return 29;
        return firstReady( { 21, 11, 9 } );

      case ClassJob::Marauder:
      case ClassJob::Warrior:
        if( finishing && available( 36 ) )
          return 36;// Mercy Stroke
        if( enemy.hateListGetHighest().get() == &player && buff( 85 ) && available( 37 ) )
          return 37;// Maim
        return firstReady( { 47, 45, 42, 35, 31 } );

      case ClassJob::Darkknight:
        if( lowMp && available( 3623 ) )
          return 3623;// Syphon Strike
        if( auto combo = firstReady( { 3627, 3632, 3619 } ) )
          return combo;
        if( !finishing && refresh( 741 ) && available( 3620 ) && enemy.hateListGetHighest().get() == &player )
          return 3620;// Scourge
        return firstReady( { 3617 } );

      case ClassJob::Pugilist:
      case ClassJob::Monk:
        if( player.hasStatusEffect( 109 ) )
        {
          if( !finishing && refresh( 246 ) && available( 66 ) )
            return 66;// Demolish
          if( available( 56 ) )
            return 56;// Snap Punch
        }
        if( player.hasStatusEffect( 108 ) )
        {
          if( buff( 101 ) && available( 61 ) )
            return 61;// Twin Snakes
          if( available( 54 ) )
            return 54;// True Strike
        }
        return firstReady( { 53 } );// Bootshine

      case ClassJob::Lancer:
      case ClassJob::Dragoon:
        if( auto combo = firstReady( { 84, 78, 88, 87 } ) )
          return combo;
        if( buff( 115 ) && available( 79 ) )
          return 79;// Heavy Thrust
        if( !finishing && refresh( 118 ) && player.getLevel() >= 50 && available( 81 ) )
          return 81;// Impulse Drive, Disembowel, Chaos Thrust
        if( !finishing && refresh( 119 ) && available( 91 ) )
          return 91;// Phlebotomize
        if( job == ClassJob::Dragoon && !available( 75 ) && available( 92 ) )
          return 92;// Jump
        return firstReady( { 75 } );

      case ClassJob::Rogue:
      case ClassJob::Ninja:
        if( finishing && available( 2246 ) )
          return 2246;// Assassinate
        if( !finishing && refresh( 508 ) && available( 2257 ) )
          return 2257;// Shadow Fang
        return firstReady( { 2255, 2242, 2240 } );

      case ClassJob::Archer:
      case ClassJob::Bard:
        if( finishing && available( 103 ) )
          return 103;// Misery's End
        if( ( buff( 130 ) || player.hasStatusEffect( 122 ) ) && available( 98 ) )
          return 98;// Straight Shot
        if( !finishing && refresh( 129 ) && available( 113 ) )
          return 113;// Windbite
        if( !finishing && refresh( 124 ) && available( 100 ) )
          return 100;// Venomous Bite
        return firstReady( { 97, 110 } );// Heavy Shot, Bloodletter

      case ClassJob::Machinist:
        if( player.hasStatusEffect( 857 ) && available( 2873 ) )
          return 2873;// Clean Shot
        if( player.hasStatusEffect( 856 ) && available( 2868 ) )
          return 2868;// Slug Shot
        if( buff( 855 ) && available( 2872 ) )
          return 2872;// Hot Shot
        if( !finishing && refresh( 854 ) && available( 2869 ) )
          return 2869;// Lead Shot
        return firstReady( { 2866 } );// Split Shot

      case ClassJob::Conjurer:
      case ClassJob::Whitemage:
        if( !lowMp && !finishing )
        {
          if( refresh( 144 ) && available( 132 ) )
            return 132;// Aero II
          if( refresh( 143 ) && available( 121 ) )
            return 121;// Aero
        }
        if( job == ClassJob::Whitemage && !lowMp && available( 3568 ) )
          return 3568;// Stone III
        return firstReady( { 127, 119 } );

      case ClassJob::Thaumaturge:
      case ClassJob::Blackmage:
      {
        const bool ice = player.hasStatusEffect( 176 ) || player.hasStatusEffect( 177 ) || player.hasStatusEffect( 178 );
        if( !finishing && !lowMp && refresh( 161 ) && available( 144 ) )
          return 144;// Thunder
        if( lowMp || ( ice && player.getMp() * 5 < player.getMaxMp() * 4 ) )
          return firstReady( { 142 } );// Blizzard
        return firstReady( { 141, 142 } );// Fire until we need to recover MP
      }

      case ClassJob::Arcanist:
      case ClassJob::Summoner:
      case ClassJob::Scholar:
      {
        const auto trance = player.getStatusEffectById( 808 );
        if( job == ClassJob::Summoner )
        {
          if( trance && available( 3582 ) &&
              ( finishing || Action::Arcanist::remaining( *trance ) < 3500 || ( lowMp && !available( 3579 ) ) ) )
            return 3582;
          if( available( 3581 ) )
            return 3581;
          if( !finishing && refresh( 179 ) && refresh( 180 ) && refresh( 189 ) && available( 3580 ) )
            return 3580;
          if( available( 181 ) && Action::Arcanist::fester( player, enemy ) == 300 )
            return 181;
        }
        if( !player.hasStatusEffect( 304 ) && available( 166 ) &&
            ( lowMp || ( !finishing && player.getEffectiveLevel() >= 8 && !refresh( 179 ) ) ) )
          return 166;
        if( ( lowMp || job == ClassJob::Arcanist ) && available( 167 ) )
          return 167;
        if( !finishing && !lowMp )
        {
          if( refresh( 189 ) && available( 178 ) )
            return 178;// Bio II
          if( refresh( 180 ) && available( 168 ) )
            return 168;// Miasma
          if( refresh( 179 ) && available( 164 ) )
            return 164;// Bio
        }
        if( job == ClassJob::Scholar && !lowMp && available( 3584 ) )
          return 3584;// Broil
        if( job == ClassJob::Summoner && ( trance || player.getMp() * 2 > player.getMaxMp() ) && available( 3579 ) )
          return 3579;// Ruin III
        return firstReady( { 163 } );
      }

      case ClassJob::Astrologian:
        if( !lowMp && !finishing )
        {
          if( refresh( 843 ) && available( 3608 ) )
            return 3608;// Combust II
          if( refresh( 838 ) && available( 3599 ) )
            return 3599;// Combust
        }
        return firstReady( { 3598, 3596 } );// Malefic II, Malefic

      default:
        return 0;
    }
  }
}// namespace Sapphire::World::CompanionCombat
