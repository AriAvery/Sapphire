#include "TimelineQuestBattle.h"
#include <Actor/EventObject.h>
#include <Actor/BNpc.h>
#include <Action/ActionLut.h>
#include <Encounter/Encounter.h>
#include <Manager/ActionMgr.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>
#include <StatusEffect/StatusEffect.h>
#include <Manager/EventMgr.h>
#include <Network/PacketWrappers/EventLogMessagePacket.h>
#include <Service.h>
#include <Util/UtilMath.h>

using namespace Sapphire;

class ICouldHaveTrancedAllNight : public ScriptAPI::TimelineQuestBattle
{
public:
  ICouldHaveTrancedAllNight() :
    TimelineQuestBattle( 149, "ICouldHaveTrancedAllNight", { 0.f, 29.f, 0.f }, 3, 255 )
  {
  }

  void onInit( QuestBattle& instance ) override
  {
    TimelineQuestBattle::onInit( instance );
    // The six pockets share the quest director. Each becomes usable only
    // when its wave exposes it and the preceding meditation has finished.
    static constexpr Common::Vector3 positions[] = {
      { -16.8873f, 28.5000f, -9.7711f },
      { -0.0266f, 28.5000f, -19.4775f },
      { 16.8612f, 28.4885f, -9.7506f },
      { 16.9147f, 28.5000f, 9.7520f },
      { -0.0188f, 28.5000f, 19.4898f },
      { -16.8812f, 28.5000f, 9.7618f }
    };
    for( uint32_t i = 0; i < 6; ++i )
    {
      auto pocket = instance.addEObj( "Aether" + std::to_string( i + 1 ), 2006281 + i, 0, 5919142 + i,
                                      4, positions[ i ], 1.f, 0.f, 1 );
      pocket->setOnTalkHandler( [ i ]( Entity::Player& player, Entity::EventObjectPtr object,
                                      TerritoryPtr area, uint64_t ) {
        auto duty = area->getAsQuestBattle();
        if( !canMeditate( duty, player, object, i ) || player.getCurrentAction() )
          return;

        std::weak_ptr< QuestBattle > owner = duty;
        Common::Service< World::Manager::EventMgr >::ref().eventActionStart( player, duty->getDirectorId(), 19,
          [ owner, object, i ]( Entity::Player& user, uint32_t, uint64_t ) {
            auto battle = owner.lock();
            if( !canMeditate( battle, user, object, i ) )
              return;

            object->setHidden( true );
            static constexpr uint32_t images[] = { 3281, 3283, 3285, 3286, 3287, 3288 };
            auto message = [ & ]( uint32_t id ) {
              battle->queuePacketForZone( user, Network::Packets::WorldPackets::Server::makeEventLogMessage(
                user.getId(), battle->getDirectorId(), id, {} ), true );
            };
            message( images[ i ] );
            attune( *battle, user, i + 1 );
            if( i == 5 )
              message( 3289 );
            battle->setSequence( static_cast< uint8_t >( i + 3 ) );
          }, nullptr, 0 );
      } );
    }
  }

private:
  static void attune( QuestBattle& battle, Entity::Player& user, uint16_t stacks )
  {
    // The duty has its own six-stack attunement, separate from Aetherflow.
    constexpr uint16_t attunement = 908;
    auto player = battle.getPlayerPtr();
    if( stacks == 1 )
    {
      auto effect = StatusEffect::make_StatusEffect( attunement, player, player, 0, 3000 );
      effect->setParam( stacks );
      battle.addDutyEffect( effect );
    }
    else if( stacks < 6 )
    {
      if( auto effect = user.getStatusEffectById( attunement ) )
      {
        effect->setParam( stacks );
        Network::Util::Packet::sendActorControl( user.getInRangePlayerIds( true ), user.getId(),
          Network::ActorControl::SetStatusStack, effect->getSlot(), attunement, stacks );
      }
    }
    else
    {
      user.removeSingleStatusEffectById( attunement );
      const std::vector< World::Action::StatusModifier > modifiers = { { Common::ParamModifier::MagicDamagePercent, 10 } };
      battle.addDutyEffect( StatusEffect::make_StatusEffect( 808, player, player, 15000, modifiers, 32769, 3000 ) );
      auto encounter = battle.getEncounter( "ICouldHaveTrancedAllNight" );
      if( auto helper = encounter ? encounter->getBNpc( 5959636 ) : nullptr )
      {
        helper->warpTo( user.getPos() );
        static const World::Action::ActionEntry signal{};
        Common::Service< World::Manager::ActionMgr >::ref().handleTargetedAction( *helper, 5074, helper->getId(), 0, 0, &signal );
      }
    }
  }

  static bool canMeditate( const QuestBattlePtr& duty, Entity::Player& player,
                           const Entity::EventObjectPtr& object, uint32_t index )
  {
    return duty && duty->getState() == Event::Director::DutyInProgress &&
           duty->getPlayerPtr().get() == &player && player.isAlive() &&
           player.getTerritoryId() == duty->getGuId() && duty->getSequence() == index + 2 &&
           !object->getPermissionInvisibility() && Common::Util::distance( player.getPos(), object->getPos() ) <= 5.f;
  }
};

EXPOSE_SCRIPT( ICouldHaveTrancedAllNight );
