#pragma once

#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/GamePacket.h>
#include <Util/Util.h>
#include <Common.h>
#include "Actor/Player.h"
#include "Actor/BNpc.h"
#include "Territory/HowlingEye.h"
#include <ForwardsCommon.h>
#include "Inventory/Item.h"
#include "StatusEffect/StatusEffect.h"

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  // Castrum Meridianum's reapers, Livia's first phase and Black Eft are
  // human riders in 3.3 BNpcBase rows with Model 0, shown on magitek mounts.
  // Livia uses mount 16, the others use the black magitek mount 14.
  inline uint8_t castrumMagitekMountId( const Entity::BNpc& bnpc )
  {
    if( bnpc.getTerritoryTypeId() != 217 )
      return 0;
    const auto baseId = bnpc.getBNpcBaseId();
    const auto nameId = bnpc.getBNpcNameId();
    if( baseId == 2027 && nameId == 2118 )
      return 16;
    if( ( ( baseId == 2248 || baseId == 2254 ) && nameId == 2092 ) ||
        ( baseId == 1995 && nameId == 1486 ) ||
        ( baseId == 1882 && nameId == 557 ) )
      return 14;
    return 0;
  }

  inline bool isCastrumMagitekRider( const Entity::BNpc& bnpc )
  {
    return castrumMagitekMountId( bnpc ) != 0;
  }

  /**
  * @brief The packet sent to spawn a player.
  */
  class NpcSpawnPacket : public ZoneChannelPacket< FFXIVIpcPlayerSpawn >
  {
  public:
    NpcSpawnPacket( Entity::BNpc& bnpc, Entity::Player& target, const Entity::SubActor* pSubActor = nullptr ) :
      ZoneChannelPacket< FFXIVIpcPlayerSpawn >( !pSubActor ? bnpc.getId() :
        ( pSubActor->actorId ? pSubActor->actorId : Common::INVALID_GAME_OBJECT_ID ), target.getId() )
    {
      initialize( bnpc, target, pSubActor );
    };

  private:
    void initialize( Entity::BNpc& bnpc, Entity::Player& target, const Entity::SubActor* pSubActor )
    {
      // todo: figure out unkown offsets
      m_data.ClassJob = static_cast< uint8_t >( bnpc.getClass() );
      //m_data.ActiveType = static_cast< uint8_t >( bnpc.getStatus() );

      m_data.LayoutId = bnpc.getLayoutId();
      m_data.FATE = bnpc.getFateId();
      if( !pSubActor )
      {
        const auto& claim = bnpc.getFirstAttack();
        m_data.FirstAttackType = claim.type;
        m_data.FirstAttackId = claim.id;
      }
      m_data.Hp = bnpc.getHp();
      m_data.Mp = bnpc.getMp();
      m_data.HpMax = bnpc.getMaxHp();
      m_data.Lv = bnpc.getLevel();
      m_data.ModeArgs = bnpc.getPose();
      m_data.ContentId = bnpc.getDirectorId();

      memcpy( m_data.Customize, bnpc.getLookArray(), sizeof( m_data.Customize ) );
      memcpy( m_data.Equipment, bnpc.getModelArray(), sizeof( m_data.Equipment ) );

      m_data.Pos[ 0 ] = bnpc.getPos().x;
      m_data.Pos[ 1 ] = bnpc.getPos().y;
      m_data.Pos[ 2 ] = bnpc.getPos().z;
      m_data.Dir = bnpc.getRotUInt16();
      m_data.BindId = bnpc.getBoundInstanceId();

      m_data.Rank = bnpc.getRank();
      m_data.MainWeapon = bnpc.getWeaponMain();
      m_data.SubWeapon = bnpc.getWeaponSub();
      m_data.ActiveType = bnpc.getAggressionMode() != 1 ? 2 : 1;
      // The starter duties use type 3 for hostiles, including stationary summons.
      // Madison's parrot and Ifrit's plume helper share their battalion but use type 1.
      const auto territory = bnpc.getTerritoryTypeId();
      if( ( territory == 157 && bnpc.getBNpcBaseId() == 1436 ) || bnpc.getLayoutId() == 4126284 )
        m_data.ActiveType = 1;
      else if( ( territory == 157 || territory == 161 || territory == 164 || bnpc.getLayoutId() == 4126276 ) &&
               bnpc.getEnemyType() == 4 && bnpc.getAggressionMode() != 1 )
        m_data.ActiveType = 3;

      m_data.ClassJob = 0;

      m_data.MainTarget = bnpc.getTargetObjectId();
      m_data.ParentId = Common::INVALID_GAME_OBJECT_ID;
      // Quest Create packets carry the player entity at 0x14 and the initiating
      // range or object at 0x18. A party claim never replaces the personal owner.
      const bool questEnemy = !pSubActor && bnpc.isQuestEnemy();
      m_data.OwnerId = questEnemy ? bnpc.getTriggerOwnerId() : Common::INVALID_GAME_OBJECT_ID;
      m_data.TriggerId = questEnemy ? bnpc.getQuestTriggerId() : bnpc.getTriggerOwnerId();
      if( questEnemy && ( m_data.ContentId >> 16 ) == 1 )
      {
        m_data.ParentId = 0;
        m_data.ActiveType = 2;
        // The script may add enmity only after pushActor has sent Create.
        if( !m_data.MainTarget || bnpc.getTargetId() == Common::INVALID_GAME_OBJECT_ID )
          m_data.MainTarget = m_data.OwnerId;
      }
      m_data.ChannelingTarget = bnpc.getChannelingTarget();
      m_data.Channeling = m_data.ChannelingTarget != Common::INVALID_GAME_OBJECT_ID ? 1 : 0;
      m_data.Flag = bnpc.getDisplayFlags();
      // All 42 field quest Creates in the 3.3 captures enter with both
      // battle display bits set, even before the first swing.
      constexpr uint32_t questBattleFlags = 0x03;
      if( questEnemy && bnpc.isAlive() && m_data.FirstAttackType && ( m_data.ContentId >> 16 ) == 1 )
        m_data.Flag |= questBattleFlags;

      //m_data.u23 = 0x04;
      //m_data.u24 = 256;
      const bool castrumMagitekRider = !pSubActor && isCastrumMagitekRider( bnpc );
      m_data.Mode = static_cast< uint8_t >( bnpc.getStatus() );
      // Living Castrum riders spawn in the same mounted mode a player uses.
      // Death and other statuses keep their own Mode.
      if( castrumMagitekRider && bnpc.isAlive() && bnpc.getStatus() == Common::ActorStatus::Idle )
        m_data.Mode = static_cast< uint8_t >( Common::ActorStatus::Mounted );
      m_data.ObjKind = bnpc.getObjKind();
      m_data.ObjType = 5;
      // The 3.3 Create packet uses byte 0x27f for the part slot on a
      // child, or the first of four model attribute states on the parent.
      static_assert( offsetof( FFXIVIpcPlayerSpawn, PartsState ) + 1 == 0x27f );
      if( !pSubActor && bnpc.getPartParentId() != Common::INVALID_GAME_OBJECT_ID )
      {
        m_data.ObjType = 1;
        m_data.ParentId = bnpc.getPartParentId();
        if( territory == 441 )
          m_data.LayoutId = 0; // Tioman's wing layouts are server-side encounter keys.
        m_data.PartsState[ 1 ] = bnpc.getPartIndex();
      }
      else if( !pSubActor )
      {
        const auto& states = bnpc.getPartStates();
        m_data.PartsState[ 1 ] = states[ 0 ];
        m_data.PartsState[ 2 ] = states[ 1 ];
        m_data.State[ 0 ] = states[ 2 ];
        m_data.State[ 1 ] = states[ 3 ];
      }
      if( territory == 208 && bnpc.getLayoutId() >= World::HowlingEye::FirstMonolith &&
          bnpc.getLayoutId() < World::HowlingEye::FirstMonolith + World::HowlingEye::Pillars )
        m_data.State[ 2 ] = World::HowlingEye::modelState( bnpc.getHp() );
      // ref to bnpcbase.battalion, 0 is friendly npc rest are ???
      m_data.Battalion = bnpc.getEnemyType();

      m_data.ModelCharaId = bnpc.getModelChara();

      m_data.NpcId = bnpc.getBNpcBaseId();
      m_data.NameId = bnpc.getBNpcNameId();
      if( !pSubActor && ( ( m_data.FATE >= 196 && m_data.FATE <= 207 ) || bnpc.getLayoutId() == 72002701 ) &&
          m_data.NpcId == 882 && m_data.NameId == 887 )
        m_data.Mount.Id = 42; // Sleipnir in the 3.3 Mount sheet.
      if( castrumMagitekRider )
        m_data.Mount.Id = castrumMagitekMountId( bnpc );

      // todo: map out flags
      if( bnpc.hasFlag( Entity::BNpcFlag::Untargetable ) )
        m_data.Flag |= 0x08;

      m_data.PermissionInvisibility = bnpc.hasFlag( Entity::BNpcFlag::Invisible ) ? 1 : bnpc.getPermissionInvisibility();

      if( bnpc.getInstanceObjectInfo() )
      {
        m_data.LinkCountLimit = bnpc.getInstanceObjectInfo()->LinkCountLimit;
        m_data.LinkFamily = bnpc.getInstanceObjectInfo()->LinkFamily;
        m_data.LinkGroup = bnpc.getInstanceObjectInfo()->LinkGroup;
        m_data.LinkParent = bnpc.getInstanceObjectInfo()->LinkParent;
        m_data.LinkRange = bnpc.getInstanceObjectInfo()->LinkRange;
        m_data.LinkReply = bnpc.getInstanceObjectInfo()->LinkReply;
      }

      assert( target.getId() != bnpc.getId() );

      if( bnpc.getLayoutId() == 4126284 || bnpc.getLayoutId() == 4270034 || bnpc.getLayoutId() == 5778003 )
      {
        // The helper model is invisible. The capture sets only untargetable
        // and leaves visibility permissions clear so the client can show casts.
        m_data.ParentId = 0;
        m_data.PermissionInvisibility = 0;
      }
      if( auto owner = bnpc.getBuddyOwner() )
      {
        m_data.OwnerId = owner->getId();
        m_data.ActiveType = 1;
        m_data.Battalion = 0;
        if( Entity::SummonedPet::identify( bnpc ) )
        {
          // 3.3 Create for a summoned pet links both fields to the summoner.
          m_data.ObjType = 2;
          m_data.ParentId = owner->getId();
          m_data.MpMax = bnpc.getMaxMp();
        }
        else
        {
          m_data.ObjType = 3;
          m_data.BuddyScale = 100;
          const auto& name = owner->getBuddyName();
          strncpy( reinterpret_cast< char* >( m_data.Name ), name.empty() ? "Chocobo" : name.c_str(), sizeof( m_data.Name ) - 1 );
        }
      }
      m_data.Index = pSubActor && pSubActor->actorId ? target.getSpawnIdForActorId( pSubActor->actorId ) :
                     target.getSpawnIdForActorId( bnpc.getId(), pSubActor ? pSubActor->ordinal : 0 );
      if( pSubActor )
      {
        // The original Navel helper uses invisible model 480. The parent
        // Titan must never be cloned on screen for the two Weight warnings.
        if( territory == 206 && bnpc.getLayoutId() == 4039257 )
        {
          m_data.LayoutId = 4145900;
          m_data.NpcId = 434;
          m_data.ModelCharaId = 480;
          m_data.ParentId = 0;
          m_data.PermissionInvisibility = 0;
        }
        // The FATE Charybdis casters are separate, invisible BNpcBase 570
        // actors. Sending the parent's model leaves stationary Behemoths behind.
        if( territory == 155 && ( bnpc.getFateId() == 505 || bnpc.getFateId() == 506 ) &&
            bnpc.getBNpcNameId() == 655 && pSubActor->name.find( "Charybdis" ) == 0 )
        {
          m_data.LayoutId = 0;
          m_data.NpcId = 570;
          m_data.ModelCharaId = 480;
          m_data.ParentId = 0;
          m_data.PermissionInvisibility = 0;
        }
        if( !pSubActor->actorId )
        {
          m_data.ParentId = bnpc.getId();
          m_data.PermissionInvisibility = 1;
        }
        m_data.Flag |= 0x08;
        m_data.MainTarget = Common::INVALID_GAME_OBJECT_ID64;
        m_data.Pos[ 0 ] = pSubActor->pos.x;
        m_data.Pos[ 1 ] = pSubActor->pos.y;
        m_data.Pos[ 2 ] = pSubActor->pos.z;
        m_data.Dir = Common::Util::floatToUInt16Rot( pSubActor->rot );
        return;
      }

      if( !target.isActorSpawnIdValid( m_data.Index ) )
        return;
      // 0x20 == spawn hidden to be displayed by the spawneffect control
      //m_data.displayFlags = bnpc.getDisplayFlags();

      //m_data.currentMount = bnpc.getCurrentMount();
      //m_data.persistentEmote = bnpc.getPersistentEmote();

      uint64_t currentTimeMs = Common::Util::getTimeMs();

      for( auto const& effect : bnpc.getStatusEffectMap() )
      {
        m_data.Status[ effect.first ].Id = effect.second->getId();
        m_data.Status[ effect.first ].Time = static_cast< float >( effect.second->getDuration() -
                                                                       ( currentTimeMs -
                                                                         effect.second->getStartTimeMs() ) ) / 1000;
        m_data.Status[ effect.first ].Source = effect.second->getSrcActorId();
        m_data.Status[ effect.first ].SystemParam = effect.second->getParam();
      }

    };
  };

  inline auto makeClaimPacket( const Entity::BNpc& enemy )
  {
    auto packet = makeZonePacket< FFXIVIpcFirstAttack >( enemy.getId() );
    const auto claim = enemy.getFirstAttack();
    packet->data().Type = claim.type;
    packet->data().Id = claim.id;
    return packet;
  }

  // setQuestOwner runs before pushActor, when the enemy has no viewers.
  // Replay the claim only to the viewer receiving this Create, including
  // players returning to range after the initial ambush.
  template< typename Send >
  void sendNpcSpawn( Entity::BNpc& npc, Entity::Player& viewer, Send send )
  {
    auto spawn = std::make_shared< NpcSpawnPacket >( npc, viewer );
    send( spawn );
    if( npc.isAlive() && npc.isQuestEnemy() && spawn->data().FirstAttackType )
    {
      auto claim = makeClaimPacket( npc );
      claim->setTargetActor( viewer.getId() );
      send( claim );
    }
  }

}// namespace Sapphire::Network::Packets::WorldPackets::Server
