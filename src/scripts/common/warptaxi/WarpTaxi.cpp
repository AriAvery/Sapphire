#include <ScriptObject.h>
#include <Actor/Player.h>

#include "Territory/InstanceObjectCache.h"
#include "Territory/Territory.h"

#include <Exd/ExdData.h>
#include <Manager/HousingMgr.h>
#include <Network/Util/PacketUtil.h>
#include <Service.h>

using namespace Sapphire;

class WarpTaxi : public Sapphire::ScriptAPI::EventScript
{
public:
  WarpTaxi() :
    Sapphire::ScriptAPI::EventScript( 0x00020000 )
  {
  }

  void onTalk( uint32_t eventId, Entity::Player& player, uint64_t actorId ) override
  {
    auto pWarp = exdData().getRow< Excel::Warp >( eventId );
    if( !pWarp )
      return;

    // Warp scene 0 cancels immediately for an unqualified traveler. Play Ivory
    // Sparrow's own refusal instead, with no callback that could start travel.
    constexpr uint32_t ivorySparrow = 131162;
    constexpr uint32_t whereTheHeartIsGoblet = 66749;
    if( eventId == ivorySparrow && !player.isQuestCompleted( whereTheHeartIsGoblet ) )
    {
      const auto talk = pWarp->data().UnqualifiedPreTalk;
      eventMgr().eventStart( player, actorId, talk, Event::EventHandler::Nest, 0, 5 );
      eventMgr().playScene( player, talk, 0, HIDE_HOTBAR | NO_DEFAULT_CAMERA, { 0 }, nullptr );
      return;
    }

    // Both ferries land at the same pier. Only the Old Gridania route requires
    // the housing quest. The client silently cancels scene 0 if it is locked.
    constexpr uint32_t romarique = 131158;
    constexpr uint32_t whereTheHeartIs = 66748;
    if( eventId == romarique && !player.isQuestCompleted( whereTheHeartIs ) )
    {
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage,
        "Complete Where the Heart Is (The Lavender Beds) to unlock this ferry. "
        "For your first visit, take the ferry beside Emblyn at Mirror Planks in the Central Shroud." );
      return;
    }

    auto qualifiedPreResult = [ this, range = pWarp->data().PopRange ]( Entity::Player& player, const Event::SceneResult& result ) {
      if( result.errorCode || result.getResult( 0 ) != 1 )
        return;

      auto destination = exdData().getRow< Excel::Level >( range );
      if( destination && teriMgr().isHousingTerritory( destination->data().TerritoryType ) )
        selectWard( player, result.actorId, range, destination->data().TerritoryType );
      else
        warpMgr().requestPopRange( player, Common::WARP_TYPE_TOWN_TRANSLATE, range );
    };

    eventMgr().playScene( player, eventId, 0, HIDE_HOTBAR, { 1 }, qualifiedPreResult );
  }

private:
  void selectWard( Entity::Player& player, uint64_t actorId, uint32_t range, uint16_t district )
  {
    // Warp scene 0 confirms housing travel without asking for a ward.
    // ExitRange.OnScene00000 reads the district as its first scene argument.
    constexpr uint32_t exitRange = 0x140001;
    eventMgr().eventStart( player, actorId, exitRange, Event::EventHandler::Nest, 0, 0 );
    eventMgr().playScene( player, exitRange, 0, NO_DEFAULT_CAMERA | HIDE_HOTBAR, { district },
      [ this, range, district ]( Entity::Player& player, const Event::SceneResult& result ) {
        if( result.errorCode || result.numOfResults < 2 || result.results.size() < 2 || result.getResult( 0 ) != 1 )
          return;

        const auto ward = result.getResult( 1 );
        if( ward > INT8_MAX )
          return;

        auto& housing = Common::Service< World::Manager::HousingMgr >::ref();
        auto zone = teriMgr().getTerritoryByGuId( housing.toLandSetId( district, static_cast< int8_t >( ward ) ) );
        auto landing = instanceObjectCache().getPopRangeInfo( range );
        if( !zone || !landing || zone->getTerritoryTypeId() != district || landing->m_territoryTypeId != district )
        {
          Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "That housing ward is unavailable." );
          return;
        }

        warpMgr().requestMoveTerritory( player, Common::WARP_TYPE_EXIT_RANGE, zone->getGuId(),
                                        landing->m_pos, landing->m_rotation );
      } );
  }
};

EXPOSE_SCRIPT( WarpTaxi );
