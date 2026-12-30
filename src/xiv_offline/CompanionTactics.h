#pragma once

#include "CompanionCombat.h"
#include "OfflineRoster.h"
#include <utility>
#include <Action/Job/Ninja.h>
#include <Action/Positionals.h>

namespace Sapphire::World::CompanionCombat
{
  using Common::ClassJob;

  // Level sync preserves cooldowns and party membership. Remove job effects
  // whose granting skill is no longer available, including stance stacks.
  inline void syncStances( Entity::Player& player )
  {
    const auto level = player.getEffectiveLevel();
    switch( player.getClass() )
    {
      case ClassJob::Paladin:
        if( level < 40 ) player.removeSingleStatusEffectById( 79 );
        if( level < 30 ) player.removeSingleStatusEffectById( 78 );
        break;
      case ClassJob::Warrior:
        if( level < 52 ) player.removeStatusEffectById( { 729, 730, 731, 732, 733, 734 } );
        if( level < 30 ) player.removeStatusEffectById( { 91, 93, 94, 95, 96, 97 } );
        break;
      case ClassJob::Darkknight:
        if( level < 30 ) player.removeStatusEffectById( { 743, 751, 752 } );
        break;
      case ClassJob::Monk:
      case ClassJob::Pugilist:
        if( level < 40 ) player.removeSingleStatusEffectById( 103 );
        if( level < 22 ) player.removeSingleStatusEffectById( 104 );
        break;
      case ClassJob::Ninja:
      case ClassJob::Rogue:
        if( level < 45 ) player.removeStatusEffectById( { 496, 500, 507 } );
        if( level < 30 ) player.removeSingleStatusEffectById( 490 );
        if( level < 6 ) player.removeSingleStatusEffectById( 489 );
        break;
      case ClassJob::Bard:
        if( level < 52 ) player.removeSingleStatusEffectById( 865 );
        break;
      case ClassJob::Machinist:
        if( level < 52 ) player.removeSingleStatusEffectById( 858 );
        break;
      case ClassJob::Astrologian:
        if( level < 50 ) player.removeSingleStatusEffectById( 840 );
        if( level < 30 ) player.removeSingleStatusEffectById( 839 );
        break;
      case ClassJob::Dragoon:
        if( level < 54 ) player.removeStatusEffectById( { 736, 802, 803 } );
        break;
      case ClassJob::Blackmage:
        if( level < 56 ) player.removeSingleStatusEffectById( 868 );
        break;
      default: break;
    }
  }

  // Return actions, never add effects directly. The normal cast, costs and
  // impact rules still apply. A second use of an active toggle removes it.
  inline uint16_t stance( Entity::Player& player, const Recasts& recasts, uint64_t tick,
                          bool defending, bool barrierHealer, bool fighting )
  {
    auto toggle = [&]( uint16_t action, uint16_t status ) -> uint16_t {
      return !player.hasStatusEffect( status ) && ready( player, action, recasts, tick ) ? action : 0;
    };
    const auto level = player.getEffectiveLevel();
    switch( player.getClass() )
    {
      case ClassJob::Paladin:
        return defending && level >= 40 ? toggle( 28, 79 ) : toggle( 26, 78 );
      case ClassJob::Warrior:
        if( defending ) return toggle( 48, 91 );
        if( level >= 52 ) return toggle( 3548, 729 );
        return player.hasStatusEffect( 91 ) && ready( player, 48, recasts, tick ) ? 48 : 0;
      case ClassJob::Darkknight:
        if( defending != player.hasStatusEffect( 743 ) && ready( player, 3629, recasts, tick ) )
          return 3629;
        if( fighting && player.getMp() * 2 > player.getMaxMp() )
          return toggle( 3628, 751 );
        break;
      case ClassJob::Pugilist:
      case ClassJob::Monk:
        if( player.getClass() == ClassJob::Monk && level >= 40 )
          return toggle( 63, 103 );
        return toggle( 60, 104 );
      case ClassJob::Rogue:
      case ClassJob::Ninja:
        return level >= 30 ? toggle( 2252, 490 ) : toggle( 2243, 489 );
      case ClassJob::Bard:
        if( fighting ) return toggle( 3559, 865 );
        break;
      case ClassJob::Machinist:
        if( fighting ) return toggle( 2880, 858 );
        break;
      case ClassJob::Astrologian:
        if( fighting && ( player.hasStatusEffect( 839 ) || player.hasStatusEffect( 840 ) ) )
          return 0;
        return barrierHealer && level >= 50 ? toggle( 3605, 840 ) : toggle( 3604, 839 );
      default:
        break;
    }
    return 0;
  }

  inline bool secureLead( Entity::Player& player, Entity::BNpc& enemy )
  {
    auto top = enemy.hateListGetHighest();
    if( top.get() != &player )
      return false;
    const auto hate = enemy.hateListGetHighestValue();
    if( hate <= player.getEffectiveLevel() * 5u )
      return false;
    for( const auto& [ id, entry ] : std::as_const( enemy ).getHateList() )
      if( id != player.getId() && entry->m_hateAmount * 4ull >= hate * 3ull )
        return false;
    return true;
  }

  // Branch only at a valid combo link. A second tank may contribute damage
  // but must never assist with Halone, Butcher's Block or Power Slash.
  inline uint16_t tankAttack( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts,
                              uint64_t tick, bool assisting )
  {
    const auto usable = [&]( uint16_t id ) { return ready( player, id, recasts, tick ); };
    const bool safe = assisting || secureLead( player, enemy );
    const bool hurt = player.getHp() * 10ull < player.getMaxHp() * 7ull;
    const bool lasting = enemy.getHp() * 5ull >= enemy.getMaxHp();
    const auto level = player.getEffectiveLevel();
    switch( player.getClass() )
    {
      case ClassJob::Gladiator:
      case ClassJob::Paladin:
        if( safe && player.getClass() == ClassJob::Paladin )
        {
          if( usable( 3538 ) ) return 3538; // Goring Blade
          if( usable( 3539 ) ) return 3539; // Royal Authority
          if( level >= 54 && lasting && needsRefresh( enemy, player.getId(), 725 ) && usable( 15 ) )
            return 15;
        }
        if( assisting )
        {
          if( usable( 29 ) && !usable( 9 ) && player.getClass() == ClassJob::Paladin ) return 29;
          if( usable( 15 ) ) return 15;
          return usable( 9 ) ? 9 : 0;
        }
        break;
      case ClassJob::Marauder:
      case ClassJob::Warrior:
        if( safe )
        {
          if( player.hasStatusEffect( 734 ) && player.hasStatusEffect( 729 ) && usable( 3549 ) ) return 3549;
          if( player.hasStatusEffect( 97 ) && player.hasStatusEffect( 91 ) && usable( 49 ) ) return 49;
          if( hurt && usable( 42 ) ) return 42;
          if( usable( 45 ) ) return 45;
          if( usable( 42 ) ) return 42;
          if( ( assisting || needsRefresh( player, player.getId(), 85 ) ) && usable( 37 ) ) return 37;
          if( assisting ) return usable( 31 ) ? 31 : 0;
        }
        break;
      case ClassJob::Darkknight:
        if( safe )
        {
          if( ( hurt || player.hasStatusEffect( 752 ) ) && usable( 3632 ) ) return 3632;
          if( usable( 3637 ) ) return 3637;
          if( usable( 3632 ) ) return 3632;
          if( usable( 3623 ) ) return 3623;
          if( lasting && needsRefresh( enemy, player.getId(), 741 ) && usable( 3620 ) ) return 3620;
          return usable( 3617 ) ? 3617 : 0;
        }
        if( usable( 3627 ) ) return 3627;
        if( usable( 3619 ) ) return 3619;
        if( usable( 3632 ) ) return 3632;
        return usable( 3617 ) ? 3617 : 0;
      default:
        break;
    }
    return selectAttack( player, enemy, recasts, tick );
  }

  // Only spend attack cooldowns on a target that will survive the next hit.
  // Casters may finish their spell after the GCD, so they also get a chance
  // to use Raging Strikes and Quelling Strikes between long casts.
  inline uint16_t borrowedSupport( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts,
                                   uint64_t tick, bool defending )
  {
    if( !player.getBorrowAction().front() ) return 0;
    const auto usable = [&]( uint16_t id ) { return borrowedReady( player, id, recasts, tick ); };
    const auto hp = player.getHp() * 100ull / std::max( 1u, player.getMaxHp() );
    const bool targeted = enemy.hateListGetHighest().get() == &player;
    if( hp < 55 && usable( 57 ) ) return 57; // Second Wind
    if( hp < 70 && ( defending || targeted ) )
    {
      if( !player.hasStatusEffect( 71 ) && !player.hasStatusEffect( 74 ) &&
          !player.hasStatusEffect( 740 ) && !player.hasStatusEffect( 747 ) )
      {
        if( usable( 32 ) ) return 32; // Foresight
        if( usable( 13 ) ) return 13; // Awareness
        if( usable( 77 ) ) return 77; // Keen Flurry
      }
      if( usable( 12 ) ) return 12; // Convalescence
    }
    if( hp < 80 && usable( 34 ) ) return 34; // Bloodbath
    if( player.getTp() <= 500 && usable( 80 ) ) return 80; // Invigorate
    if( enemy.getHp() * 5ull < enemy.getMaxHp() ) return 0;
    if( targeted && usable( 104 ) ) return 104; // Quelling Strikes
    if( targeted && enemy.hasAction() && usable( 143 ) ) return 143; // Surecast
    const auto gcd = recasts.find( 58 );
    const bool weave = gcd != recasts.end() && gcd->second > tick + 600;
    if( !weave && !Common::OfflineRoster::isCaster( static_cast< int >( player.getClass() ) ) ) return 0;
    if( usable( 101 ) ) return 101; // Raging Strikes
    if( !weave ) return 0;
    if( usable( 59 ) ) return 59; // Internal Release
    if( usable( 99 ) ) return 99; // Hawk's Eye
    // Blood for Blood also increases incoming damage.
    if( hp >= 85 && !targeted && !enemy.hasAction() && usable( 85 ) ) return 85;
    return 0;
  }

  // Weave self buffs between global recasts. Never replace a ready weaponskill
  // with a chain of instant abilities, or commit movement during a dodge.
  inline uint16_t supportAction( Entity::Player& player, Entity::BNpc& enemy, const Recasts& recasts,
                                 uint64_t tick, bool defending )
  {
    const auto usable = [&]( uint16_t id ) { return ready( player, id, recasts, tick ); };
    const bool hurt = player.getHp() * 10ull < player.getMaxHp() * 7ull;
    const bool critical = player.getHp() * 10ull < player.getMaxHp() * 4ull;
    if( defending && hurt )
    {
      switch( player.getClass() )
      {
        case ClassJob::Paladin:
        case ClassJob::Gladiator:
          if( !player.hasStatusEffect( 71 ) && !player.hasStatusEffect( 74 ) )
          {
            if( critical && usable( 17 ) ) return 17;
            if( usable( 10 ) ) return 10;
          }
          break;
        case ClassJob::Warrior:
        case ClassJob::Marauder:
          if( player.hasStatusEffect( 91 ) && usable( 3552 ) ) return 3552;
          if( usable( 32 ) ) return 32;
          break;
        case ClassJob::Darkknight:
          if( !player.hasStatusEffect( 740 ) && !player.hasStatusEffect( 747 ) )
          {
            if( critical && usable( 3636 ) ) return 3636;
            if( usable( 3618 ) ) return 3618;
          }
          break;
        default: break;
      }
    }
    if( auto action = borrowedSupport( player, enemy, recasts, tick, defending ) )
      return action;
    // A long spell can consume the whole GCD, leaving no weaving window.
    if( player.getClass() == ClassJob::Blackmage && !player.hasStatusEffect( 868 ) &&
        enemy.getHp() * 5ull >= enemy.getMaxHp() && usable( 3575 ) )
      return 3575;
    const auto gcd = recasts.find( 58 );
    if( gcd == recasts.end() || gcd->second <= tick + 600 || enemy.getHp() * 5ull < enemy.getMaxHp() )
      return 0;
    switch( player.getClass() )
    {
      case ClassJob::Paladin:
      case ClassJob::Gladiator:
        if( usable( 20 ) ) return 20;
        break;
      case ClassJob::Warrior:
        if( ( player.hasStatusEffect( 91 ) || player.hasStatusEffect( 729 ) ) &&
            !player.hasStatusEffect( 97 ) && !player.hasStatusEffect( 734 ) && usable( 52 ) ) return 52;
        if( usable( 38 ) ) return 38;
        break;
      case ClassJob::Darkknight:
        if( player.hasStatusEffect( 743 ) )
        {
          if( player.getMp() * 4 < player.getMaxMp() * 3 && usable( 3631 ) ) return 3631;
        }
        else if( usable( 3625 ) ) return 3625;
        if( player.hasStatusEffect( 751 ) && !player.hasStatusEffect( 752 ) &&
            player.getLastComboActionId() == 3623 && player.getMp() * 2 > player.getMaxMp() && usable( 3635 ) )
          return 3635;
        break;
      case ClassJob::Dragoon:
        if( !player.hasStatusEffect( 736 ) && usable( 3553 ) ) return 3553;
        if( player.getLastComboActionId() == 78 && usable( 83 ) ) return 83;
        break;
      case ClassJob::Monk:
      case ClassJob::Pugilist:
        if( usable( 59 ) ) return 59;
        break;
      case ClassJob::Archer:
      case ClassJob::Bard:
        if( enemy.hateListGetHighest().get() == &player && usable( 104 ) ) return 104;
        if( usable( 101 ) ) return 101;
        break;
      case ClassJob::Machinist:
        if( player.hasStatusEffect( 857 ) && usable( 2876 ) ) return 2876;
        if( !player.hasStatusEffect( 862 ) )
        {
          if( usable( 2867 ) ) return 2867;
          if( usable( 2879 ) ) return 2879;
        }
        break;
      default: break;
    }
    return 0;
  }

  inline uint16_t recoverMana( Entity::Player& caster, const Recasts& recasts, uint64_t tick )
  {
    if( caster.getMp() * 10ull >= caster.getMaxMp() * 7ull ) return 0;
    uint16_t id = 0;
    switch( caster.getClass() )
    {
      case ClassJob::Conjurer:
      case ClassJob::Whitemage: id = 130; break; // Shroud of Saints
      case ClassJob::Astrologian: id = 3607; break; // Luminiferous Aether
      case ClassJob::Scholar:
        if( !caster.hasStatusEffect( 304 ) ) id = 166;
        break;
      default: break;
    }
    return id && ready( caster, id, recasts, tick ) ? id : 0;
  }

  // Derive the next sign from the real five-second mudra effect. Never cast
  // a result without the signs, and let an expired sequence start over.
  inline uint16_t ninjutsu( Entity::Player& player, const Recasts& recasts, uint64_t tick )
  {
    namespace Ninja = Action::Ninja;
    const auto level = player.getEffectiveLevel();
    const auto sequence = Ninja::sequence( player );
    if( level < 30 || sequence == Ninja::Failed || player.getRecastGroup( Ninja::MudraSlot ) > 0.f ||
        !ready( player, 2259, recasts, tick ) ) return 0;
    if( !sequence )
    {
      const auto gcd = recasts.find( 58 );
      if( gcd == recasts.end() || gcd->second <= tick + 1000 ) return 0;
      // Jin, Chi, Ten for Huton. Ten, Chi for Raiton or add Jin for Suiton.
      return level >= 45 && !player.hasStatusEffect( Ninja::Huton ) ? 2263 : 2259;
    }
    if( sequence == 3 && level >= 45 ) return 2261;
    if( sequence == Ninja::append( 3, 2 ) && level >= 45 ) return 2259;
    if( sequence == 1 && level >= 35 ) return 2261;
    if( sequence == Ninja::append( 1, 2 ) && ready( player, 2258, recasts, tick ) ) return 2263;
    return Ninja::resolve( sequence );
  }

  inline Action::Facing preferredFacing( Entity::Player& player, Entity::BNpc& enemy,
                                         const Recasts& recasts, uint64_t tick )
  {
    const auto gcd = recasts.find( 58 );
    const auto next = selectAttack( player, enemy, recasts,
                                    gcd == recasts.end() ? tick : std::max( tick, gcd->second ) );
    if( next == 53 && player.hasStatusEffect( 107 ) ) return Action::Facing::Rear;
    if( Action::ActionLut::validEntryExists( next ) )
    {
      const auto& entry = Action::ActionLut::getEntry( next );
      if( entry.rearPotency > entry.potency ) return Action::Facing::Rear;
      if( entry.flankPotency > entry.potency ) return Action::Facing::Flank;
    }
    // Stay out of frontal cleaves between positionals.
    return Action::Facing::Rear;
  }

  inline uint16_t singleHeal( Entity::Player& caster, Entity::Player& ally, int hp, bool fighting,
                              const Recasts& recasts, uint64_t tick, uint16_t basic )
  {
    const auto usable = [&]( uint16_t id ) { return ready( caster, id, recasts, tick ); };
    const bool tank = ally.getRole() == Common::Role::Tank;
    switch( caster.getClass() )
    {
      case ClassJob::Whitemage:
        if( hp < 22 && usable( 140 ) ) return 140; // Benediction
        if( hp < 55 && usable( 3570 ) ) return 3570;
        if( hp < 35 && usable( 140 ) ) return 140;
        if( fighting && tank && hp >= 50 && !ally.hasStatusEffect( 158 ) && usable( 137 ) ) return 137;
        [[fallthrough]];
      case ClassJob::Conjurer:
        if( ( hp < 45 || caster.hasStatusEffect( 155 ) ) && usable( 135 ) ) return 135;
        break;
      case ClassJob::Scholar:
        if( hp < 50 && usable( 189 ) ) return 189;
        if( !ally.hasStatusEffect( 297 ) && !ally.hasStatusEffect( 837 ) &&
            caster.getMp() * 2 > caster.getMaxMp() && usable( 185 ) ) return 185;
        break;
      case ClassJob::Astrologian:
        if( hp < 50 && usable( 3614 ) ) return 3614;
        if( hp < 45 && usable( 3610 ) ) return 3610;
        if( fighting && tank && hp >= 50 && usable( 3595 ) &&
            ( ( caster.hasStatusEffect( 839 ) && !ally.hasStatusEffect( 835 ) ) ||
              ( caster.hasStatusEffect( 840 ) && !ally.hasStatusEffect( 837 ) && !ally.hasStatusEffect( 297 ) ) ) )
          return 3595;
        break;
      default:
        break;
    }
    return basic;
  }
}
