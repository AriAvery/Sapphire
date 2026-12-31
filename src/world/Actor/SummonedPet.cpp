#include "SummonedPet.h"
#include "BNpc.h"
#include "Player.h"
#include <Action/Action.h>
#include <Action/Job/Arcanist.h>
#include <Action/Job/Astrologian.h>
#include <Math/CalcStats.h>
#include <Manager/ActionMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Navi/NaviProvider.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <Territory/Territory.h>
#include <Util/UtilMath.h>
#include <xiv_offline/OfflineParty.h>
#include <cmath>

using namespace Sapphire;
using namespace Sapphire::Entity;
using namespace Sapphire::World::Manager;

namespace
{
  using Pet = SummonedPet;
  namespace Packet = Sapphire::Network::Util::Packet;
  namespace ACN = Sapphire::World::Action::Arcanist;
  using Mod = Common::ParamModifier;
  constexpr uint16_t bases[] = { 0, 1012, 1011, 1013, 1014, 1015, 1008, 1009, 3256, 3257 };
  constexpr uint16_t names[] = { 0, 1401, 1400, 1402, 1403, 1404, 1398, 1399, 3666, 3667 };

  // PetAction is the hotbar key. Action supplies cast time, range, geometry and recast.
  struct Skill { uint8_t pet; uint16_t action, potency; };
  constexpr Skill skills[] = {
    {}, {}, {}, {}, {}, {}, {}, {}, {},
    { 1, 637, 90 }, { 1, 638, 80 }, { 1, 639, 80 }, { 1, 640, 0 },
    { 2, 633, 70 }, { 2, 634, 70 }, { 2, 635, 0 }, { 2, 636, 60 },
    { 5, 792, 110 }, { 5, 793, 90 }, { 5, 794, 90 }, { 5, 795, 0 }, { 5, 796, 250 },
    { 4, 787, 85 }, { 4, 788, 70 }, { 4, 789, 0 }, { 4, 790, 70 }, { 4, 791, 200 },
    { 3, 797, 110 }, { 3, 798, 135 }, { 3, 799, 0 }, { 3, 800, 110 }, { 3, 801, 200 },
    { 6, 802, 0 }, { 6, 803, 0 }, { 6, 804, 0 }, { 6, 805, 0 },
    { 7, 806, 0 }, { 7, 807, 0 }, { 7, 810, 0 }, { 7, 811, 0 }
  };
  static_assert( std::size( skills ) == 40 );

  TerritoryPtr zoneOf( Player& owner )
  {
    return Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( owner.getTerritoryId() );
  }

  bool enemyOf( Player& owner, Chara& target )
  {
    auto npc = target.getAsBNpc();
    return npc && npc->isAlive() && !npc->hasFlag( Untargetable | Invisible ) && owner.isHostile( target ) &&
           owner.getTerritoryId() == target.getTerritoryId() && owner.getBoundEncounterId() == target.getBoundEncounterId() &&
           owner.canResolveAction( target ) && Common::Util::distance( owner.getPos(), target.getPos() ) <= 35.f;
  }

  bool allyOf( Player& owner, Chara& target )
  {
    return target.isAlive() && ( &target == &owner || target.getId() == owner.summon().actorId() ||
           ( target.isPlayer() && owner.getPartyId() && target.getAsPlayer()->getPartyId() == owner.getPartyId() ) ) &&
           target.getBoundEncounterId() == owner.getBoundEncounterId() && owner.canResolveAction( target );
  }

  CharaPtr lookup( Player& owner, uint64_t id )
  {
    auto actor = owner.lookupTargetById( id );
    return actor && actor->isChara() ? actor->getAsChara() : nullptr;
  }

  // Virtual owners are OfflineParty companions: real Players with no client session at all.
  bool isVirtual( Player& owner )
  {
    return World::OfflineParty::isCompanion( owner.getId() );
  }

  uint8_t signature( Pet::Kind kind )
  {
    return kind == Pet::Garuda ? 21 : kind == Pet::Titan ? 26 : kind == Pet::Ifrit ? 31 : 0;
  }
}

SummonedPet::Kind SummonedPet::identify( const BNpc& actor )
{
  if( actor.getBuddyOwner() )
    for( uint8_t i = 1; i < std::size( bases ); ++i )
      if( actor.getBNpcBaseId() == bases[ i ] && actor.getBNpcNameId() == names[ i ] )
        return static_cast< Kind >( i );
  return None;
}

SummonedPet::Kind SummonedPet::select( Player& owner, uint32_t spell )
{
  const auto job = owner.getClass();
  const auto level = owner.getEffectiveLevel();
  if( job == Common::ClassJob::Machinist )
    return spell == 2864 && level >= 40 ? Rook : spell == 2865 && level >= 50 ? Bishop : None;
  if( job != Common::ClassJob::Arcanist && job != Common::ClassJob::Summoner && job != Common::ClassJob::Scholar )
    return None;
  if( spell == 180 && job == Common::ClassJob::Summoner && level >= 30 )
    return Ifrit;
  if( spell == 165 && level >= 4 )
  {
    if( job == Common::ClassJob::Scholar ) return Eos;
    // Companions carry no quest flags, so for them the level 45 Summoner quest is mirrored by effective level.
    if( job == Common::ClassJob::Summoner && ( isVirtual( owner ) ? level >= 45 : owner.isQuestCompleted( 1095 ) ) )
      return Garuda;
    return Emerald;
  }
  if( spell == 170 && level >= 15 )
  {
    if( job == Common::ClassJob::Scholar ) return Selene;
    if( job == Common::ClassJob::Summoner && owner.isQuestCompleted( 1092 ) ) return Titan;
    return Topaz;
  }
  return None;
}

BNpcPtr SummonedPet::actor( Player& owner ) const
{
  if( m_actor == Common::INVALID_GAME_OBJECT_ID )
    return nullptr;
  auto zone = zoneOf( owner );
  auto pet = zone ? zone->getActiveBNpcByEntityId( m_actor ) : nullptr;
  return pet && pet->getBuddyOwner().get() == &owner && identify( *pet ) == m_kind ? pet : nullptr;
}

void SummonedPet::hotbar( Player& owner ) const
{
  if( isVirtual( owner ) )
    return;
  Packet::sendActorControlSelf( owner, owner.getId(), Network::ActorControl::SetPet,
                                m_kind, m_motion, m_response, m_tactics );
}

void SummonedPet::spawn( Player& owner, Territory& zone )
{
  auto info = std::make_shared< Common::BNpcCacheEntry >();
  info->BaseId = bases[ m_kind ];
  info->NameId = names[ m_kind ];
  info->ActiveType = 1;
  info->WanderingRange = 1;
  info->Level = owner.getEffectiveLevel();
  auto pos = turret() ? m_destination : owner.getPos();
  if( auto nav = zone.getNaviProvider(); nav && !turret() )
  {
    auto p = nav->findNearestPosition( pos.x + 1.5f * std::cos( owner.getRot() ), pos.z - 1.5f * std::sin( owner.getRot() ) );
    if( Common::Util::distance( p, pos ) < 2.5f && std::abs( p.y - pos.y ) < 1.f )
      pos = p;
  }
  info->x = pos.x;
  info->y = pos.y;
  info->z = pos.z;
  info->rotation = owner.getRot();
  m_actor = zone.getNextActorId();
  const auto hp = owner.getMaxHp() * ( m_kind == Titan || m_kind == Topaz ? 125 : 90 ) / 100;
  auto pet = std::make_shared< BNpc >( m_actor, info, zone, std::max( 1u, hp ), Common::BNpcType::Friendly );
  pet->setBuddyOwner( owner.getAsPlayer() );
  pet->setBoundEncounterId( owner.getBoundEncounterId() );
  if( isVirtual( owner ) )
    pet->setFateId( owner.getFateId() );
  pet->setFlag( NoRoam );
  if( turret() ) pet->setFlag( Immobile );
  pet->setDisplayFlags( 0x28 );
  // Bind the pet to its owner before the spawn packets.
  if( !isVirtual( owner ) )
  {
    Packet::sendActorControlSelf( owner, owner.getId(), Network::ActorControl::SetPetEntityId,
                                  owner.getId(), m_kind, m_actor, 1 );
  }
  Packet::sendHudParam( *pet );
  if( !turret() ) hotbar( owner );
  zone.pushActor( pet );
  pet->setDisplayFlags( 0 );
  Packet::sendActorControl( pet->getInRangePlayerIds(), m_actor, Network::ActorControl::PlaySpawnTimeline, 1, 142 );
  Packet::sendActorControl( pet->getInRangePlayerIds(), m_actor, Network::ActorControl::ToggleNameHidden, 1 );
  m_nextSkill = Common::Util::getTimeMs() + 700;
}

void SummonedPet::leave( Player& owner, Territory& zone )
{
  if( m_actor == Common::INVALID_GAME_OBJECT_ID )
    return;
  auto pet = zone.getActiveBNpcByEntityId( m_actor );
  if( pet && pet->getBuddyOwner().get() == &owner )
  {
    if( auto cast = pet->getCurrentAction() )
      cast->interrupt();
    pet->setCurrentAction( nullptr );
    for( const auto& actor : pet->getInRangeActors() )
      if( auto enemy = actor->getAsBNpc(); enemy && enemy->hateListHasActor( pet ) )
        enemy->deaggro( pet );
    const auto enemies = owner.getActorIdToHateSlotMap();
    for( const auto& [ id, slot ] : enemies )
      if( auto enemy = zone.getActiveBNpcByEntityId( id ); enemy && enemy->hateListHasActor( pet ) )
        enemy->deaggro( pet );
    pet->hateListClear();
    pet->removeAreaObject();
    pet->setBuddyOwner( nullptr );
    zone.removeActor( pet );
  }
  m_actor = Common::INVALID_GAME_OBJECT_ID;
  m_motion = Heel;
  m_target = Common::INVALID_GAME_OBJECT_ID64;
  m_pending = 0;
  if( !isVirtual( owner ) )
  {
    Packet::sendActorControlSelf( owner, owner.getId(), Network::ActorControl::SetPetEntityId,
                                  owner.getId(), m_kind, m_actor, 1 );
  }
  if( turret() ) *this = {};
}

void SummonedPet::dismiss( Player& owner )
{
  if( auto zone = zoneOf( owner ) )
    leave( owner, *zone );
  *this = {};
  hotbar( owner );
}

bool SummonedPet::canCast( Player& owner, uint32_t spell, const CharaPtr& target ) const
{
  if( !owner.isAlive() || owner.getCurrentMount() )
    return false;
  if( spell == 165 || spell == 170 || spell == 180 )
    return ( !isVirtual( owner ) || !m_kind ) && select( owner, spell ) && !owner.hasStatusEffect( 791 ) &&
           zoneOf( owner ) && target.get() == &owner;
  auto pet = actor( owner );
  if( !pet || !pet->isAlive() || !owner.canResolveAction( *pet ) )
    return false;
  if( spell == 3587 )
    return owner.getClass() == Common::ClassJob::Scholar && owner.getEffectiveLevel() >= 60 &&
           ( m_kind == Eos || m_kind == Selene ) && target.get() == &owner;
  if( spell == 184 )
    return signature( m_kind ) && owner.getEffectiveLevel() >= 50 && target && enemyOf( owner, *target ) &&
           !( m_pending == signature( m_kind ) && Common::Util::getTimeMs() < m_pendingUntil ) &&
           Common::Util::getTimeMs() >= m_recasts[ signature( m_kind ) ] &&
           Common::Util::distance( owner.getPos(), target->getPos() ) <= 30.f + target->getRadius();
  if( target != pet )
    return false;
  return Common::Util::distance( owner.getPos(), pet->getPos() ) <= ( spell == 176 ? 25.f : 30.f ) &&
         ( ( spell == 171 && owner.getEffectiveLevel() >= 18 ) ||
           ( spell == 176 && owner.getEffectiveLevel() >= 42 ) ||
           ( spell == 183 && owner.getClass() == Common::ClassJob::Summoner && owner.getEffectiveLevel() >= 45 ) );
}

void SummonedPet::execute( Player& owner, uint32_t spell, const CharaPtr& target )
{
  if( !canCast( owner, spell, target ) )
    return;
  if( auto next = select( owner, spell ) )
  {
    auto zone = zoneOf( owner );
    leave( owner, *zone );
    if( !m_kind )
    {
      m_motion = Heel;
      m_response = Guard;
    }
    m_kind = next;
    m_spell = static_cast< uint16_t >( spell );
    hotbar( owner );
    spawn( owner, *zone );
  }
  else if( spell == 3587 )
    dismiss( owner );
  else if( spell == 184 )
  {
    m_pending = signature( m_kind );
    m_pendingTarget = m_target = target->getId();
    m_pendingUntil = Common::Util::getTimeMs() + 10000;
  }
}

void SummonedPet::deploy( Player& owner, uint32_t spell, const Common::Vector3& point )
{
  auto zone = zoneOf( owner );
  const auto next = select( owner, spell );
  if( !zone || ( next != Rook && next != Bishop ) ) return;
  leave( owner, *zone );
  *this = {};
  m_kind = next;
  m_spell = spell;
  m_destination = point;
  m_target = owner.getTargetId();
  spawn( owner, *zone );
}

void SummonedPet::updateTurret( Player& owner, BNpc& pet, uint64_t now )
{
  using namespace Sapphire::World::Action;
  if( now < m_nextSkill || pet.getCurrentAction() || pet.hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
    return;
  const bool rook = m_kind == Rook;
  const bool charged = pet.hasStatusEffect( 688 );
  if( pet.hasStatusEffect( 852 ) )
  {
    const auto cost = std::max( 1u, owner.getMaxMp() * 3 / 100 );
    if( owner.getMp() < cost )
    {
      pet.removeSingleStatusEffectById( 852 );
      return;
    }
    owner.setMp( owner.getMp() - cost );
    Astrologian::party( owner, pet, 20.f, [&]( auto member ) {
      if( rook ) member->setTp( std::min( 1000, member->getTp() + ( charged ? 60 : 30 ) ) );
      else if( !member->hasStatusEffect( 751 ) )
        member->restoreMP( Math::CalcStats::calcMpRefresh( charged ? 100 : 50, member->getEffectiveLevel() ) );
    } );
    m_nextSkill = now + 3000;
    return;
  }
  const bool virtualOwner = isVirtual( owner );
  auto target = lookup( owner, virtualOwner ? owner.getTargetId() : m_target );
  const auto inReach = [&]( const CharaPtr& mob ) {
    return mob && enemyOf( owner, *mob ) &&
      Common::Util::distance( pet.getPos(), mob->getPos() ) <= ( rook ? 40.f : 6.f ) + mob->getRadius();
  };
  if( !inReach( target ) )
  {
    target.reset();
    // A companion's engagement is controlled by its party orders.
    if( !virtualOwner )
      for( const auto& [ id, slot ] : owner.getActorIdToHateSlotMap() )
        if( auto enemy = lookup( owner, id ); inReach( enemy ) ) { target = enemy; break; }
    if( !target ) return;
  }
  pet.setTargetId( target->getId() );
  if( rook )
  {
    auto zone = zoneOf( owner );
    if( !zone ) return;
    if( auto nav = zone->getNaviProvider(); nav && !nav->visible( pet.getPos(), target->getPos(), target->getId() ) )
      return;
    pet.face( target->getPos() );
  }
  ActionEntry entry{};
  entry.targetFilter = Common::TargetFilter::Enemies;
  entry.aggroModifier = 1.f;
  entry.potency = ( rook ? 80 : 60 ) * ( charged ? 2 : 1 );
  if( charged )
  {
    auto& vulnerability = entry.statuses.target.emplace_back();
    vulnerability.id = rook ? 493 : 494;
    vulnerability.flag = 32770;
    vulnerability.duration = 10000;
    vulnerability.statusRefreshPolicy = 1;
  }
  const auto action = charged ? ( rook ? 3588 : 3589 ) : ( rook ? 2891 : 2892 );
  if( Common::Service< ActionMgr >::ref().handleTargetedAction( pet, action, rook ? target->getId() : pet.getId(), 0, 0, &entry ) )
    m_nextSkill = now + 3000;
  else m_nextSkill = now + 500;
}

bool SummonedPet::command( Player& owner, uint32_t key, uint64_t target, const Common::Vector3* point )
{
  auto pet = actor( owner );
  if( turret() || !owner.isAlive() || !pet || !pet->isAlive() || !key )
    return false;
  if( key >= std::size( skills ) )
  {
    // The targeted request can carry an Action key instead of a PetAction key.
    auto it = std::find_if( std::begin( skills ), std::end( skills ), [key]( auto skill ) { return skill.action == key; } );
    if( it == std::end( skills ) )
      return false;
    key = static_cast< uint32_t >( it - std::begin( skills ) );
  }
  auto zone = zoneOf( owner );
  auto nav = zone->getNaviProvider();
  if( key == Away )
  {
    if( !isVirtual( owner ) )
    {
      Packet::sendActorControlSelf( owner, owner.getId(), Network::ActorControl::LogPetWithdrawal, pet->getBNpcNameId() );
    }
    dismiss( owner );
    return true;
  }
  if( key == Place )
  {
    if( !point || !nav || pet->getAgentId() == -1 || !std::isfinite( point->x ) || !std::isfinite( point->y ) || !std::isfinite( point->z ) ||
        Common::Util::distance( owner.getPos(), *point ) > 30.f )
      return false;
    auto destination = nav->findNearestPosition( point->x, point->z );
    if( Common::Util::distance( *point, destination ) > 2.f ||
        !nav->visible( owner.getPos(), destination ) )
      return false;
    m_destination = destination;
  }
  if( key >= Heel && key <= Stay )
  {
    m_motion = static_cast< uint8_t >( key );
    if( key == Stay ) m_destination = pet->getPos();
    if( nav && pet->getAgentId() != -1 )
    {
      nav->resetMoveTarget( pet->getAgentId() );
      pet->setNaviIsPathing( false );
    }
  }
  else if( key == Guard || key == Steady )
  {
    m_response = static_cast< uint8_t >( key );
    m_target = Common::INVALID_GAME_OBJECT_ID64;
    if( key == Steady )
    {
      m_pending = 0;
      if( auto action = pet->getCurrentAction() )
        action->interrupt();
      pet->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
    }
  }
  else if( key == Sic || key == Obey )
  {
    auto enemy = lookup( owner, target );
    if( enemy && enemyOf( owner, *enemy ) )
      m_target = enemy->getId();
    else if( m_kind != Eos && m_kind != Selene )
      return false;
    m_tactics = static_cast< uint8_t >( key );
  }
  else
  {
    const auto& skill = skills[ key ];
    const auto now = Common::Util::getTimeMs();
    if( skill.pet != m_kind || key == signature( m_kind ) || now < m_recasts[ key ] ||
        ( m_pending && m_pending == signature( m_kind ) && now < m_pendingUntil ) )
      return false;
    auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( skill.action );
    if( !row || row->data().Level > owner.getEffectiveLevel() )
      return false;
    auto aim = row->data().SelectRange ? lookup( owner, target ) : pet->getAsChara();
    if( !aim || ( aim != pet && !( key == 32 || key == 36 ? allyOf( owner, *aim ) : enemyOf( owner, *aim ) ) ) )
      return false;
    if( row->data().SelectRange && aim == pet && key != 32 && key != 36 )
      return false;
    m_pending = static_cast< uint8_t >( key );
    m_pendingTarget = aim->getId();
    m_pendingUntil = now + 8000;
    if( aim != pet && aim->isBattleNpc() ) m_target = aim->getId();
  }
  m_nextUpdate = 0;
  hotbar( owner );
  if( !isVirtual( owner ) )
  {
    Packet::sendActorControlSelf( owner, owner.getId(), Network::ActorControl::LogPetCommand, pet->getBNpcNameId(), key );
  }
  return true;
}

bool SummonedPet::use( Player& owner, BNpc& pet, Chara& target, uint8_t key, uint64_t now )
{
  using namespace Sapphire::World::Action;
  if( !key || key >= std::size( skills ) || skills[ key ].pet != m_kind ||
      now < m_nextSkill || now < m_recasts[ key ] || pet.getCurrentAction() )
    return false;
  const auto& skill = skills[ key ];
  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( skill.action );
  if( !row || row->data().Level > pet.getLevel() )
    return false;
  const auto& data = row->data();
  if( key == 26 && ( !enemyOf( owner, target ) ||
      Common::Util::distance( pet.getPos(), target.getPos() ) > 5.f + target.getRadius() ) )
    return false;
  auto& aim = data.SelectRange ? target : static_cast< Chara& >( pet );
  if( data.SelectRange )
  {
    if( !( key == 32 || key == 36 ? allyOf( owner, aim ) : enemyOf( owner, aim ) ) ||
        Common::Util::distance( pet.getPos(), aim.getPos() ) > data.SelectRange + pet.getRadius() + aim.getRadius() )
      return false;
    auto zone = zoneOf( owner );
    if( auto nav = zone->getNaviProvider(); nav && !nav->visible( pet.getPos(), aim.getPos(), aim.getId() ) )
      return false;
    pet.face( aim.getPos() );
  }
  ActionEntry entry{};
  entry.aggroModifier = m_kind == Titan || m_kind == Topaz ? 3.f : 1.f;
  entry.potency = skill.potency;
  entry.targetFilter = Common::TargetFilter::Enemies;
  const auto effect = [&]( uint16_t id, unsigned ms, bool positive, std::vector< StatusModifier > mods = {} ) {
    auto& status = entry.statuses.target.emplace_back();
    status.id = id;
    status.duration = ms;
    status.modifiers = std::move( mods );
    status.flag = positive ? ACN::buff : 32770;
    status.statusRefreshPolicy = 1;
    if( positive ) entry.targetFilter = Common::TargetFilter::Allies;
  };
  switch( key )
  {
    case 12: case 20:
      if( !ACN::fester( owner, aim ) ) return false;
      for( auto id : { 179, 180, 189, 188 } )
        if( auto dot = ACN::owned( owner, aim, id ) )
          dot->setDuration( dot->getDuration() + 15000 );
      Network::Util::Packet::sendHudParam( aim );
      // Extension does not deal an extra hit or change the DoT's owner.
      {
        auto zone = zoneOf( owner );
        ActionResultBuilder result( pet.getAsChara(), skill.action, 1.f, zone->getNextActionResultId(), 0 );
        result.sendActionResults( { aim.getAsChara() } );
      }
      break;
    case 15: case 24:
      effect( key == 15 ? 310 : 311, 20000, true, { { Mod::DamageTakenPercent, -20 } } );
      break;
    case 16: case 25: case 27:
      effect( 2, 2000, false );
      entry.statuses.target.back().flag |= 0x1C0;
      break;
    case 26:
    {
      // Titan-Egi is m7004. VFX 248 is m7004sp_05d0t, matching action 791.
      auto& field = entry.statuses.caster.emplace_back();
      field.id = 312;
      field.duration = 15000;
      field.flag = ACN::buff | static_cast< uint32_t >( Common::StatusEffectFlag::GroundTarget );
      field.statusRefreshPolicy = 16;
      field.groundAOE.vfxId = 248;
      field.groundAOE.aoeType = Common::GroundAOEType::Damage;
      break;
    }
    case 31:
      effect( 314, 15000, false, { { Mod::TickDamage, 20 } } );
      break;
    case 29: effect( 313, 20000, true ); break;
    case 32: case 36:
      entry.targetFilter = Common::TargetFilter::Allies;
      entry.curePotency = 300;
      break;
    case 33: effect( 315, 21000, true, { { Mod::TickHeal, 100 } } ); break;
    case 34: effect( 316, 20000, true, { { Mod::MagicDefensePercent, 20 } } ); break;
    case 35: effect( 317, 20000, true ); break;
    case 37:
      effect( 7, 1000, false );
      entry.interruptCast = true;
      break;
    case 38:
      entry.targetFilter = Common::TargetFilter::Allies;
      entry.cleanse = true;
      break;
    case 39: effect( 799, 30000, true ); break;
  }
  if( key != 12 && key != 20 &&
      !Common::Service< ActionMgr >::ref().handleTargetedAction( pet, skill.action, aim.getId(), 0, 0, &entry ) )
    return false;
  m_nextSkill = now + std::max< uint32_t >( 1000, data.CastTime * 100 );
  m_recasts[ key ] = now + data.RecastTime * 100;
  return true;
}

void SummonedPet::update( Player& owner, uint64_t now )
{
  if( !m_kind || now < m_nextUpdate )
    return;
  m_nextUpdate = now + 200;
  if( !owner.isAlive() || select( owner, m_spell ) != m_kind )
    return dismiss( owner );
  auto zone = zoneOf( owner );
  if( !zone || !owner.isLoadingComplete() )
    return;
  auto pet = actor( owner );
  if( m_actor != Common::INVALID_GAME_OBJECT_ID && ( !pet || !pet->isAlive() ) )
    return dismiss( owner );
  if( owner.getCurrentMount() || ( pet && owner.getEffectiveLevel() != pet->getLevel() ) )
    return leave( owner, *zone );
  if( !pet )
    return spawn( owner, *zone );
  pet->setBoundEncounterId( owner.getBoundEncounterId() );
  const bool virtualOwner = isVirtual( owner );
  if( virtualOwner )
    pet->setFateId( owner.getFateId() );
  if( turret() ) return updateTurret( owner, *pet, now );
  auto nav = zone->getNaviProvider();
  const auto stop = [&] {
    if( nav && pet->getAgentId() != -1 && pet->getNaviIsPathing() )
    {
      nav->resetMoveTarget( pet->getAgentId() );
      pet->setNaviIsPathing( false );
    }
  };
  if( pet->getCurrentAction() || pet->hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
    return stop();
  if( m_pending && now >= m_pendingUntil )
    m_pending = 0;
  const auto order = virtualOwner ? owner.getTargetId() : m_target;
  auto target = ( virtualOwner && !owner.isInCombat() ) || order == Common::INVALID_GAME_OBJECT_ID64 ?
                nullptr : lookup( owner, order );
  if( !target || !enemyOf( owner, *target ) )
  {
    m_target = Common::INVALID_GAME_OBJECT_ID64;
    target.reset();
    if( !virtualOwner && m_response == Guard )
      for( const auto& [ id, slot ] : owner.getActorIdToHateSlotMap() )
        if( auto enemy = zone->getActiveBNpcByEntityId( id ); enemy && enemyOf( owner, *enemy ) )
        {
          target = enemy;
          if( id == owner.getTargetId() ) break;
        }
  }
  const bool fairy = m_kind == Eos || m_kind == Selene;
  const auto targetId = target && !fairy ? target->getId() : Common::INVALID_GAME_OBJECT_ID64;
  if( pet->getTargetId() != targetId )
    pet->setTargetId( targetId );
  if( m_pending )
  {
    auto aim = m_pendingTarget == pet->getId() ? pet->getAsChara() : lookup( owner, m_pendingTarget );
    if( !aim || !aim->isAlive() || ( virtualOwner && aim != target ) )
      m_pending = 0;
    else if( use( owner, *pet, *aim, m_pending, now ) )
    {
      m_pending = 0;
      return stop();
    }
  }

  const bool ranged = m_kind == Emerald || m_kind == Garuda;
  if( !m_pending && now >= m_nextSkill )
  {
    if( fairy && ( m_response == Guard || target ) )
    {
      CharaPtr patient;
      unsigned lowest = 80, wounded = 0;
      bool cleanse = false;
      for( const auto& actor : pet->getActionTargets( true ) )
      {
        auto ally = actor->getAsChara();
        if( !ally || !allyOf( owner, *ally ) || !ally->getMaxHp() ) continue;
        const auto distance = Common::Util::distance( pet->getPos(), ally->getPos() );
        const unsigned hp = ally->getHp() * 100u / ally->getMaxHp();
        if( distance <= 20 && ally->hasStatusEffectByFlag( Common::StatusEffectFlag::CanDispel ) ) cleanse = true;
        if( hp < 80 && distance <= 15 ) ++wounded;
        if( hp < lowest && distance <= 30 )
        {
          patient = ally;
          lowest = hp;
        }
      }
      if( m_tactics == Sic )
      {
        if( m_kind == Selene && cleanse && use( owner, *pet, *pet, 38, now ) ) return stop();
        if( m_kind == Eos && wounded >= 2 && use( owner, *pet, *pet, 33, now ) ) return stop();
      }
      if( patient && use( owner, *pet, *patient, m_kind == Eos ? 32 : 36, now ) ) return stop();
      if( m_tactics == Sic && target )
      {
        if( m_kind == Eos && wounded && use( owner, *pet, *pet, 35, now ) ) return stop();
        if( m_kind == Eos && use( owner, *pet, *pet, 34, now ) ) return stop();
        if( m_kind == Selene && target->getCurrentAction() && use( owner, *pet, *target, 37, now ) ) return stop();
        if( m_kind == Selene && use( owner, *pet, *pet, 39, now ) ) return stop();
      }
    }
    else if( !fairy && target )
    {
      const auto nearTarget = Common::Util::distance( pet->getPos(), target->getPos() ) <= 4.f + target->getRadius();
      if( m_tactics == Sic )
      {
        if( ranged && ACN::fester( owner, *target ) >= 200 &&
            use( owner, *pet, *target, m_kind == Emerald ? 12 : 20, now ) ) return stop();
        if( ( m_kind == Topaz || m_kind == Titan ) && pet->getHp() * 4 < pet->getMaxHp() * 3 &&
            use( owner, *pet, *pet, m_kind == Topaz ? 15 : 24, now ) ) return stop();
        if( nearTarget && m_kind == Ifrit && use( owner, *pet, *pet, 29, now ) ) return stop();
        if( nearTarget && target->getCurrentAction() && !ranged &&
            use( owner, *pet, *target, m_kind == Ifrit ? 27 : m_kind == Titan ? 25 : 16, now ) ) return stop();
        if( ( nearTarget || ranged ) && owner.getActorIdToHateSlotMap().size() > 1 &&
            use( owner, *pet, *target, m_kind == Ifrit ? 30 : m_kind == Titan ? 23 :
                 m_kind == Topaz ? 14 : m_kind == Emerald ? 11 : 19, now ) ) return stop();
      }
      constexpr uint8_t basic[] = { 0, 9, 13, 28, 22, 17, 0, 0, 0, 0 };
      static_assert( std::size( basic ) == std::size( bases ) );
      if( use( owner, *pet, *target, basic[ m_kind ], now ) ) return stop();
    }
  }

  if( pet->hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) )
    return stop();
  const bool chase = target && !fairy && m_motion == Heel;
  const auto destination = m_motion != Heel ? m_destination : chase ? target->getPos() : owner.getPos();
  const auto range = m_motion != Heel ? 0.6f : chase ? ( ranged ? 22.f : 2.f ) + pet->getRadius() + target->getRadius() : 3.f;
  const auto separation = Common::Util::distance( pet->getPos(), owner.getPos() );
  if( separation > 40.f || ( m_motion == Heel && separation > 3.f && ( !nav || pet->getAgentId() == -1 ) ) )
  {
    m_motion = Heel;
    m_target = Common::INVALID_GAME_OBJECT_ID64;
    stop();
    if( nav && pet->getAgentId() != -1 )
      pet->setAgentId( nav->updateAgentPosition( pet->getAgentId(), owner.getPos(), pet->getRadius(), pet->getRunSpeed() ) );
    pet->warpTo( owner.getPos() );
  }
  else if( nav && pet->getAgentId() != -1 && Common::Util::distance( pet->getPos(), destination ) > range )
  {
    nav->setMoveTarget( pet->getAgentId(), destination );
    pet->moveTo( destination, range );
  }
  else
    stop();
}
