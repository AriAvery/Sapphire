#pragma once

#include "Traits.h"
#include <Action/Action.h>
#include <Action/ActionResultBuilder.h>
#include <Actor/Player.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <StatusEffect/StatusEffect.h>
#include <Manager/StatusEffectMgr.h>
#include <Random/RNGMgr.h>
#include <Util/Util.h>
#include <algorithm>

namespace Sapphire::World::Action::Arcanist
{
  using Common::ParamModifier;
  constexpr uint16_t Flow = 304, Trail = 807, Trance = 808, Galvanize = 297;
  constexpr uint32_t buff = static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                            static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath );

  inline uint8_t capacity( const Entity::Chara& caster )
  {
    const auto level = traitLevel( caster, Common::ClassJob::Arcanist );
    return level >= 40 ? 3 : level >= 20 ? 2 : level >= 8 ? 1 : 0;
  }

  inline bool attunes( const Entity::Chara& caster )
  {
    return caster.getClass() == Common::ClassJob::Summoner && caster.getEffectiveLevel() >= 58;
  }

  inline void sync( Entity::Player& player )
  {
    if( auto flow = player.getStatusEffectById( Flow ) )
    {
      const auto limit = capacity( player );
      if( !limit )
        player.removeSingleStatusEffectById( Flow );
      else if( flow->getParam() > limit )
        flow->setParam( limit );
    }
    if( !attunes( player ) )
      player.removeStatusEffectById( { Trail, Trance } );
  }

  inline bool spend( Entity::Chara& caster, uint16_t id, bool consume )
  {
    auto effect = caster.getStatusEffectById( id );
    if( !effect )
      return false;
    const auto count = effect->getParam();
    if( id == Trail ? !attunes( caster ) || count != 3 : !count || count > capacity( caster ) )
      return false;
    if( consume )
    {
      if( id == Trail || count == 1 )
      {
        caster.removeSingleStatusEffectById( id );
      }
      else
      {
        effect->setParam( count - 1 );
        Network::Util::Packet::sendActorControl( caster.getInRangePlayerIds( true ), caster.getId(),
                                                 Network::ActorControl::SetStatusStack, effect->getSlot(), id, effect->getParam() );
      }
    }
    return true;
  }

  inline void grant( Entity::Chara& caster, ActionResultBuilder& results, uint16_t id )
  {
    const bool flow = id == Flow;
    if( !flow && !attunes( caster ) )
      return;
    auto old = caster.getStatusEffectById( id );
    const auto count = flow ? capacity( caster ) : std::min( 3, old ? old->getParam() + 1 : 1 );
    if( !count )
      return;
    const auto flags = flow ? buff | static_cast< uint32_t >( Common::StatusEffectFlag::Permanent ) : buff;
    if( old )
      results.replaceStatusEffectSelf( old, id, flow ? 0 : 30000, count, {}, flags );
    else
      results.applyStatusEffectSelf( id, flow ? 0 : 30000, count, {}, flags );
  }

  inline uint32_t remaining( const Sapphire::StatusEffect::StatusEffect& effect )
  {
    const auto end = effect.getStartTimeMs() + effect.getDuration();
    const auto now = Common::Util::getTimeMs();
    return end > now ? static_cast< uint32_t >( end - now ) : 0;
  }

  inline Sapphire::StatusEffect::StatusEffectPtr owned( const Entity::Chara& caster, const Entity::Chara& target, uint16_t id )
  {
    for( const auto& [ slot, effect ] : target.getStatusEffectMap() )
      if( effect->getId() == id && effect->getSrcActorId() == caster.getId() && remaining( *effect ) )
        return effect;
    return nullptr;
  }

  inline uint16_t fester( const Entity::Chara& caster, const Entity::Chara& target )
  {
    uint16_t potency = 0;
    for( auto id : { 179, 180, 189 } )
      if( owned( caster, target, id ) )
        potency += 100;
    return potency;
  }

  inline bool roll( int percent )
  {
    return Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< int >( 1, 100 ).next() <= percent;
  }

  // Bane copies only the caster's three DoTs, never the Miasma side effects.
  inline bool spread( Action& action, Entity::Chara& caster, Entity::Chara& origin )
  {
    int affected = 0;
    for( auto& enemy : action.getHitCharas() )
    {
      if( enemy.get() == &origin || !caster.isHostile( *enemy ) || !caster.canResolveAction( *enemy ) )
        continue;
      const bool reset = roll( 15 );
      bool applied = false;
      for( auto spell : { 164, 168, 178 } )
      {
        const auto& statuses = ActionLut::getEntry( spell ).statuses.target;
        if( statuses.empty() )
          continue;
        auto dot = statuses.front();
        auto original = owned( caster, origin, dot.id );
        if( !original )
          continue;
        if( !reset )
          dot.duration = std::min( dot.duration, remaining( *original ) );
        if( !dot.duration )
          continue;
        if( affected >= 3 )
          for( auto& mod : dot.modifiers )
            if( mod.modifier == ParamModifier::TickDamage )
              mod.value /= 2;
        action.applyStatusEffect( enemy, dot, false );
        applied = true;
      }
      if( applied )
        ++affected;
    }
    return affected > 0;
  }

  inline int barrier( const Sapphire::StatusEffect::StatusEffect& shield )
  {
    const auto& mods = shield.getModifiers();
    auto it = mods.find( ParamModifier::DamageBarrier );
    return it == mods.end() ? 0 : it->second;
  }

  // Galvanize uses the resolved cure amount, including overheal, not a percent of max HP.
  inline void shield( const Entity::CharaPtr& source, const Entity::CharaPtr& target, int amount,
                      uint32_t duration, uint16_t status = Galvanize )
  {
    if( !target->isAlive() || !duration || amount <= 0 )
      return;
    for( uint16_t id : { 297, 837 } )
      if( auto old = target->getStatusEffectById( id ); old && barrier( *old ) > amount )
        return;
    target->removeStatusEffectById( { Galvanize, 837 } );
    auto& effects = Common::Service< Manager::StatusEffectMgr >::ref();
    effects.applyStatusEffect( source, target, status, duration, 0, {}, buff, false );
    if( auto effect = target->getStatusEffectById( status ) )
      effect->setModifier( ParamModifier::DamageBarrier, amount );
  }

  inline void deploy( Action& action, const Entity::CharaPtr& caster, const Entity::CharaPtr& origin )
  {
    auto eye = owned( *caster, *origin, 185 );
    auto ward = owned( *caster, *origin, Galvanize );
    for( auto& member : action.getHitCharas() )
    {
      if( member == origin )
        continue;
      if( ward )
        shield( caster, member, barrier( *ward ), remaining( *ward ) );
      if( eye && remaining( *eye ) )
        action.getActionResultBuilder()->applyStatusEffect( member, 185, remaining( *eye ), 0, {}, buff, false, true );
    }
  }
}
