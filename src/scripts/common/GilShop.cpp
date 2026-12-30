#include <Actor/Player.h>
#include <Inventory/Item.h>
#include <Manager/PlayerMgr.h>
#include <Manager/ShopMgr.h>
#include <Network/Util/PacketUtil.h>
#include <ScriptObject.h>
#include <Service.h>

using namespace Sapphire;

class GilShop : public ScriptAPI::EventScript
{
public:
  GilShop() : EventScript( 0x00040000 )
  {
  }

  void onTalk( uint32_t eventId, Entity::Player& player, uint64_t actorId ) override
  {
    auto count = static_cast< uint32_t >( player.getSoldItems().size() );
    eventMgr().playScene( player, eventId, 0, SceneFlags, { count }, [ this ]( Entity::Player& player, const Event::SceneResult& result ) {
      if( result.errorCode == Common::EVENT_SCENE_SUCCESS && result.sceneId == 0 && result.numOfResults && result.getResult( 0 ) == 1 )
      {
        auto& shops = Common::Service< World::Manager::ShopMgr >::ref();
        showShop( player, result.eventId, shops.getGilShopList( player, result.eventId ) );
      }
    } );
  }

private:
  static constexpr auto SceneFlags = HIDE_HOTBAR | NO_DEFAULT_CAMERA;
  static constexpr uint16_t ShopScene = 40;

  void showShop( Entity::Player& player, uint32_t eventId, std::vector< uint32_t > params, bool oldestFirst = true )
  {
    if( params.empty() )
      return;

    eventMgr().playScene( player, eventId, ShopScene, SceneFlags, std::move( params ),
                          [ this, oldestFirst ]( Entity::Player& player, const Event::SceneResult& result ) {
                            onTransaction( player, result, oldestFirst );
                          } );
  }

  void onTransaction( Entity::Player& player, const Event::SceneResult& result, bool oldestFirst )
  {
    if( result.errorCode != Common::EVENT_SCENE_SUCCESS || result.sceneId != ShopScene )
      return;

    // The client finishes releasing shop controls when scene 255 returns.
    if( result.numOfResults == 1 && !result.results.empty() && result.getResult( 0 ) == 1 )
    {
      eventMgr().playScene( player, result.eventId, 255, SceneFlags );
      return;
    }

    auto& shops = Common::Service< World::Manager::ShopMgr >::ref();
    const auto shop = result.eventId;
    uint32_t command = 0, index = 0, itemId = 0;
    bool success = false;
    if( result.numOfResults >= 2 && result.results.size() >= result.numOfResults && !result.getResult( 0 ) )
    {
      command = result.getResult( 1 );
      // An unsupported command is not an exit or a rejected purchase. Refresh
      // the full list, including its original oldest-first buyback ordering.
      if( command < 1 || command > 3 )
      {
        showShop( player, shop, shops.getGilShopList( player, shop ) );
        return;
      }
      if( result.numOfResults == 255 && ( command == 1 || command == 2 ) )
      {
        index = result.getResult( 3 );
        const auto quantity = result.getResult( 5 );
        itemId = result.getResult( 6 );
        if( command == 1 )
          success = shops.purchaseGilShopItem( player, shop, index, itemId, quantity );
        else if( result.actorId != player.getId() )
          success = shops.sellGilShopItem( player, shop, result.getResult( 2 ), index, itemId, quantity );
      }
      else if( result.numOfResults == 5 && command == 3 )
      {
        // Buyback identifies a sold slot, not a row in the merchant's stock.
        index = result.getResult( 2 );
        const auto& sales = player.getSoldItems();
        if( index < sales.size() )
        {
          const auto slot = oldestFirst ? static_cast< uint32_t >( sales.size() - 1 - index ) : index;
          itemId = sales[ slot ].item->getId();
          success = shops.buyBackItem( player, slot, result.getResult( 3 ), result.getResult( 4 ) );
        }
      }
    }

    if( !success )
    {
      World::Manager::PlayerMgr::sendDebug( player, "Rejected gil shop {} transaction {} for item {}", shop, command, itemId );
      Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage,
                                       "The transaction failed. Check your gil and inventory space, then reopen the shop." );
      eventMgr().playScene( player, shop, 255, SceneFlags );
      return;
    }
    // A stock purchase leaves the previous buyback list on screen.
    showShop( player, shop, shops.getGilShopUpdate( player, shop, command, itemId, index ), command == 1 && oldestFirst );
  }
};

EXPOSE_SCRIPT( GilShop );
