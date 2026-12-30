#include "TestSuites.h"

#include <Actor/Player.h>
#include <Action/AdditionalActions.h>
#include <Action/ActionResultBuilder.h>
#include <Action/ItemAction.h>
#include <Database/DatabaseDef.h>
#include <Exd/ExdData.h>
#include <Inventory/Item.h>
#include <Logging/Logger.h>
#include <Manager/ActionMgr.h>
#include <Manager/QuestMgr.h>
#include <Manager/ItemMgr.h>
#include <Manager/TaskMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Network/GameConnection.h>
#include <Network/Hive.h>
#include <Network/PacketDef/Zone/ClientZoneDef.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/PacketWrappers/EffectPacket1.h>
#include <Network/PacketWrappers/ModelEquipPacket.h>
#include <Network/PacketWrappers/GearSetPackets.h>
#include <Network/PacketWrappers/UpdateInventorySlotPacket.h>
#include <StatusEffect/StatusEffect.h>
#include <Territory/Territory.h>
#include <Service.h>
#include <xiv_offline/Workshop.h>
#include <Quest/Relic.h>
#include <xiv_offline/Wishlist.h>
#include <Network/PacketWrappers/OfflineServicePackets.h>
#include <Network/PacketWrappers/RetainerListPacket.h>
#include <Network/PacketWrappers/ZoneInventoryPackets.h>
#include <Util/Util.h>

using namespace Sapphire;
using namespace Sapphire::Common;

namespace Sapphire::World::Tests
{
  namespace
  {
    bool checkStackSplit( Entity::Player& player )
    {
      auto stack = player.addItem( 4552, 5 );
      if( !stack || player.getItemAt( Bag0, 0 ) != stack )
        return false;

      player.splitItem( Bag0, 0, Bag0, 4, 5 );
      if( player.getItemAt( Bag0, 0 ) != stack || player.getItemAt( Bag0, 4 ) )
        return false;

      // An aborted purchase must revert the split and debit together, both in
      // the live inventory and on a fresh load. Reading balances must not mint items.
      auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      if( db.queryOne( "SELECT 1 FROM charaitemcurrency WHERE CharacterId = 0" ) )
        return false;
      db.execute( Db::CHARA_CURRENCYINV_INS, 0 );
      player.addCurrency( CurrencyType::Gil, 100 );
      const bool committed = player.commitChange( [&]( Db::Transaction& )
      {
        player.splitItem( Bag0, 0, Bag0, 4, 2 );
        player.removeCurrency( CurrencyType::Gil, 60 );
        return false;
      } );
      auto restored = Entity::make_Player();
      restored->initInventory();
      auto saved = restored->getItemAt( Bag0, 0 );
      auto count = db.queryOne( "SELECT COUNT(*) FROM charaglobalitem WHERE CharacterId = 0" );
      db.execute( "DELETE FROM charaitemcurrency WHERE CharacterId = 0" );
      if( committed || !saved || saved->getStackSize() != 5 || restored->getItemAt( Bag0, 4 ) ||
          stack->getStackSize() != 5 || player.getItemAt( Bag0, 4 ) ||
          player.getCurrency( CurrencyType::Gil ) != 100 || restored->getCurrency( CurrencyType::Gil ) != 100 ||
          count->get< uint64_t >( 1 ) != 1 )
        return false;

      player.splitItem( Bag0, 0, Bag0, 4, 2 );
      auto loaded = Entity::make_Player();
      loaded->initInventory();
      auto source = loaded->getItemAt( Bag0, 0 );
      auto split = loaded->getItemAt( Bag0, 4 );
      if( !source || !split || source->getUId() == split->getUId() || source->getStackSize() != 3 ||
          split->getStackSize() != 2 || loaded->getItemAt( Bag0, 1 ) )
        return false;

      player.discardItem( Bag0, 4 );
      player.discardItem( Bag0, 0 );
      return true;
    }

    bool checkOfflineServices()
    {
      using namespace Network::Packets::WorldPackets::Server;
      const auto path = std::filesystem::temp_directory_path() /
        ( "xiv-wishlist-" + std::to_string( Common::Util::getTimeMs() ) );
      constexpr uint32_t item = 13316;
      const auto row = Service< Data::ExdData >::ref().getRow< Excel::Item >( item );
      Wishlist list( path );
      if( !row || !row->data().SearchCategory || row->data().DisablePassedOthers ||
          list.change( 0, true ) || !list.change( item, true ) || !list.change( item, true ) )
        return false;
      Wishlist loaded( path );
      auto add = makeWishlistResult( 1, item, true, true );
      auto page = makeWishlistPage( 1, 2, loaded.items() );
      const auto& first = page->data().CatalogList[ 0 ];
      if( add->data().operation != 1 || add->data().item != item || add->data().result ||
          loaded.items().size() != 1 || first.CatalogID != item || first.StockCount || first.RequestItemCount != 1 ||
          page->data().RequestKey != 2 || page->data().NextIndex || !loaded.change( item, false ) )
        return false;
      auto removed = makeWishlistResult( 1, item, false, true );
      auto empty = makeWishlistPage( 1, 3, Wishlist( path ).items() );
      if( removed->data().operation != 2 || removed->data().item != item || empty->data().RequestKey != 3 )
        return false;
      for( const auto& entry : empty->data().CatalogList )
        if( entry.CatalogID || entry.StockCount || entry.RequestItemCount )
          return false;
      for( uint32_t id = 1; id <= 10; ++id )
        if( !loaded.change( id, true ) )
          return false;
      if( loaded.change( 11, true ) || !loaded.change( 10, true ) || Wishlist( path ).items().size() != 10 ||
          !loaded.change( 1, false ) || !loaded.change( 11, true ) || Wishlist( path ).items().back() != 11 )
        return false;
      {
        std::ofstream legacy( path );
        for( uint32_t id = 1; id <= 20; ++id )
          legacy << id << '\n';
      }
      Wishlist legacy( path );
      if( legacy.items().size() != 20 || legacy.change( 21, true ) || !legacy.change( 20, false ) ||
          Wishlist( path ).items().size() != 19 )
        return false;
      std::filesystem::remove( path );
      auto roster = makeBellSummary( 1, 77 );
      if( roster->data().context != 77 || roster->data().slots != 8 || roster->data().capacity != 2 )
        return false;
      for( uint8_t i = 0; i < roster->data().slots; ++i )
      {
        auto slot = makeEmptyBellSlot( 1, 77, i );
        if( slot->data().context != 77 || slot->data().retainerId || slot->data().slot != i )
          return false;
      }
      const auto currencies = makeCurrencySetup( 123 );
      constexpr uint32_t expected[] = { 10308, 10309, 10310, 10311, 10307, 0, 0 };
      if( currencies.size() != std::size( expected ) )
        return false;
      for( uint32_t i = 0; i < currencies.size(); ++i )
      {
        const auto& data = currencies[ i ]->data();
        if( data.category != ( i < 5 ? 0x17A : 0x17B ) || data.param1 != ( i < 5 ? i : i - 5 ) ||
            data.param2 != expected[ i ] || data.param3 || data.param4 || data.param5 || data.param6 )
          return false;
      }
      constexpr uint64_t character = 0x0040000112345678ULL;
      const auto known = makeNameReply( 123, character, "Local Test" );
      const auto unknown = makeNameReply( 123, character + 1, "" );
      const auto longName = makeNameReply( 123, character, std::string( 40, 'x' ) );
      if( known->data().contentId != character || std::string( known->data().name ) != "Local Test" ||
          unknown->data().contentId != character + 1 || longName->data().name[ 30 ] != 'x' || longName->data().name[ 31 ] )
        return false;
      for( const auto byte : unknown->data().name )
        if( byte )
          return false;
      Logger::info( "Login currency slots and 64-bit character name replies passed" );
      ZoneInventoryPackets zone( 123, 456 );
      const auto& create = zone.handIn->data();
      const auto& equip = zone.equipment->data();
      const auto& end = zone.batch->data();
      if( zone.message->data().contextId != UINT32_MAX || zone.message->data().operation != 3 ||
          zone.message->data().storage != 1000 || create.contextId != 456 || create.operationType != 1 ||
          create.srcEntity != 123 || create.srcStorageId != 2005 || create.srcContainerIndex != -1 ||
          create.dstEntity != INVALID_GAME_OBJECT_ID || create.dstStorageId != UINT32_MAX ||
          equip.contextId != 456 || equip.operationType != 19 || equip.srcEntity != 123 || equip.dstEntity != 123 ||
          equip.srcStorageId != 1000 || equip.dstStorageId != 1000 || equip.dstContainerIndex != -1 ||
          end.contextId != 456 || end.operationId != 456 || end.operationType != 5 || end.packetNum != 3 )
        return false;
      auto letters = makeEmptyLetterPage( 1, 0, 1 );
      if( letters->data().RequestKey != 1 || letters->data().NextIndex || letters->data().Index )
        return false;
      for( const auto& letter : letters->data().LetterMessage )
        if( letter.SenderCharacterID || letter.Date || letter.AppendItem.Gil.Stack )
          return false;
      Logger::info( "Wishlist add, reload, duplicate, removal, capacity and empty letter page passed" );
      return true;
    }

    bool checkConsumables( Entity::Player& player )
    {
      auto pZone = Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 148 );
      if( !pZone )
        return false;

      player.setId( 0x10000003 );
      player.setTerritoryId( pZone->getGuId() );
      player.setTerritoryTypeId( pZone->getTerritoryTypeId() );
      player.setLookAt( CharaLook::Race, 1 );
      player.setLookAt( CharaLook::Tribe, 1 );
      player.setClassJob( ClassJob::Lancer );
      player.setLevel( 50 );
      equipAdventurer( player, { 1821 } );
      const auto use = [ & ]( uint32_t key, uint16_t slot = UINT16_MAX, uint16_t bag = UINT16_MAX ) {
        Service< Manager::ActionMgr >::ref().handleItemAction( player, key, slot, bag, 31 );
        auto& tasks = Service< Manager::TaskMgr >::ref();
        const auto now = Common::Util::getTimeMs();
        tasks.update( now );
        tasks.update( now + 301 );
      };

      const auto job = static_cast< uint32_t >( player.getClass() );
      const auto strengthBefore = player.getStatValue( BaseParam::Strength );
      if( player.allocateAttribute( job + 1, 0, 1 ) || player.allocateAttribute( job, 6, 1 ) ||
          player.allocateAttribute( job, 0, UINT32_MAX ) || !player.allocateAttribute( job, 0, 25 ) ||
          !player.allocateAttribute( job, 0, 5 ) || player.allocateAttribute( job, 2, 1 ) ||
          player.getStatValue( BaseParam::Strength ) != strengthBefore + 30 || player.getPhysicalBonus()[ 0 ] != 30 )
        return false;
      // Lancer and Dragoon share a work index. Archer has a separate budget.
      player.setClassJob( ClassJob::Archer );
      if( player.getPhysicalBonus()[ 0 ] )
        return false;
      player.setClassJob( ClassJob::Dragoon );
      if( player.getPhysicalBonus()[ 0 ] != 30 )
        return false;
      player.setClassJob( ClassJob::Lancer );
      player.calculateStats();
      if( player.getStatValue( BaseParam::Strength ) != strengthBefore + 30 )
        return false;
      player.setHp( 1 );
      if( !player.addItem( 5881 ) )
        return false;
      use( 5881 );
      if( player.getPhysicalBonus()[ 0 ] || player.getStatValue( BaseParam::Strength ) != strengthBefore ||
          !player.getSlotsOfItemsInInventory( 5881 ).empty() || player.resetAttributes() )
        return false;
      player.resetRecastGroups();
      Logger::info( "Class point budget, stat refresh and reset item passed" );

      const auto [ bag, slot ] = player.getFreeBagSlot();
      auto pNormal = player.addItem( 4551, 1, false, true, false );
      auto pHigh = player.addItem( 4551, 2, true );
      auto pEther = player.addItem( 4555 );
      if( !pNormal || player.getItemAt( bag, slot ) != pNormal || !pHigh || !pEther || player.getMaxHp() < 625 )
        return false;

      player.setHp( 1 );
      player.setMp( 0 );
      use( 1004551, slot, bag );
      use( 4555, slot, bag );
      if( player.getHp() != 1 || player.getMp() || player.getRecastGroup( 58 ) || pHigh->getStackSize() != 2 )
        return false;

      use( 1004551 );
      auto pSaved = Service< Manager::ItemMgr >::ref().loadItem( pHigh->getUId() );
      if( player.getHp() != 201 || !pSaved || !pSaved->isHq() || pSaved->getStackSize() != 1 ||
          player.getRecastGroupsMax()[ 58 ] != 22.5f || player.getItemAt( bag, slot ) != pNormal )
      {
        Logger::error( "HQ potion recovery, source stack or cooldown failed, HP {}", player.getHp() );
        return false;
      }
      use( 4555 );
      use( 4551, slot, bag );
      if( player.getHp() != 201 || player.getMp() || player.getItemAt( bag, slot ) != pNormal )
        return false;

      player.resetRecastGroups();
      use( 4551, slot, bag );
      if( player.getHp() != 361 || player.getRecastGroupsMax()[ 58 ] != 25.f || player.getItemAt( bag, slot ) )
        return false;

      player.resetRecastGroups();
      use( 4555 );
      if( player.getMp() != std::min( player.getMaxMp() * 28 / 100, 90u ) || player.getHp() != 361 )
        return false;

      player.resetRecastGroups();
      player.setLevel( 10 );
      player.calculateStats();
      player.setHp( 1 );
      player.setMp( 0 );
      if( !player.addItem( 4559 ) )
        return false;
      use( 4559 );
      if( player.getHp() != 1 + player.getMaxHp() * 28 / 100 || player.getMp() != player.getMaxMp() * 24 / 100 )
        return false;

      player.resetRecastGroups();
      player.setHp( player.getMaxHp() - 1 );
      use( 1004551 );
      if( player.getHp() != player.getMaxHp() || Service< Manager::ItemMgr >::ref().loadItem( pHigh->getUId() ) )
        return false;

      const auto vit = player.getStatValue( BaseParam::Vitality );
      if( !player.addItem( 4639, 2 ) )
        return false;
      use( 4639 );
      auto pMeal = player.getStatusEffectById( 48 );
      if( !pMeal || pMeal->getParam() != 146 || pMeal->getDuration() != 1800000 ||
          player.getStatValue( BaseParam::Vitality ) != vit + 1 )
      {
        Logger::error( "Marmot Steak param {}, duration {}, vitality {} -> {}", pMeal ? pMeal->getParam() : 0,
                       pMeal ? pMeal->getDuration() : 0, vit, player.getStatValue( BaseParam::Vitality ) );
        return false;
      }
      use( 4639 );
      pMeal = player.getStatusEffectById( 48 );
      if( !pMeal || pMeal->getDuration() < 3590000 || player.getStatValue( BaseParam::Vitality ) != vit + 1 )
        return false;
      // Simulate a partially elapsed meal before saving it.
      pMeal->setDuration( 120000 );
      const auto savedMeal = Action::ItemAction::saveMeal( player );
      if( savedMeal.param != 146 || !savedMeal.remainingMs || savedMeal.remainingMs > 120000 )
        return false;
      player.removeSingleStatusEffectById( 48 );
      if( player.getStatusEffectById( 48 ) || player.getStatValue( BaseParam::Vitality ) != vit )
        return false;
      Action::ItemAction::restoreMeal( player, savedMeal );
      Action::ItemAction::restoreMeal( player, { 10146, 60000 } );
      pMeal = player.getStatusEffectById( 48 );
      if( !pMeal || pMeal->getParam() != 146 || pMeal->getDuration() != savedMeal.remainingMs ||
          player.getStatValue( BaseParam::Vitality ) != vit + 1 )
        return false;
      player.removeSingleStatusEffectById( 48 );
      if( player.getStatValue( BaseParam::Vitality ) != vit )
        return false;
      const auto emptyMeal = Action::ItemAction::saveMeal( player );
      if( emptyMeal.param || emptyMeal.remainingMs )
        return false;
      Action::ItemAction::restoreMeal( player, emptyMeal );
      Action::ItemAction::restoreMeal( player, { 146, 0 } );
      Action::ItemAction::restoreMeal( player, { 0, 60000 } );
      Action::ItemAction::restoreMeal( player, { 20146, 5000 } );
      if( player.getStatusEffectById( 48 ) || player.getStatValue( BaseParam::Vitality ) != vit )
        return false;

      if( !player.addItem( 4639, 1, true ) )
        return false;
      use( 1004639 );
      pMeal = player.getStatusEffectById( 48 );
      if( !pMeal || pMeal->getParam() != 10146 )
        return false;
      const auto hqVit = player.getStatValue( BaseParam::Vitality );
      const auto hqMeal = Action::ItemAction::saveMeal( player );
      if( hqMeal.param != 10146 || !hqMeal.remainingMs )
        return false;
      player.removeSingleStatusEffectById( 48 );
      if( player.getStatusEffectById( 48 ) || player.getStatValue( BaseParam::Vitality ) != vit )
        return false;
      Action::ItemAction::restoreMeal( player, hqMeal );
      pMeal = player.getStatusEffectById( 48 );
      if( !pMeal || pMeal->getParam() != 10146 || pMeal->getDuration() != hqMeal.remainingMs ||
          player.getStatValue( BaseParam::Vitality ) != hqVit )
        return false;
      // The save can precede the next status cleanup tick.
      pMeal->setDuration( 0 );
      const auto expired = Action::ItemAction::saveMeal( player );
      if( expired.param || expired.remainingMs )
        return false;
      player.removeSingleStatusEffectById( 48 );
      if( player.getStatValue( BaseParam::Vitality ) != vit )
        return false;

      const auto strength = player.getStatValue( BaseParam::Strength );
      player.resetRecastGroups();
      if( !player.addItem( 4594, 1, true ) )
        return false;
      use( 1004594 );
      const auto medicine = Action::ItemAction::saveMeal( player );
      if( medicine.param || medicine.remainingMs || !player.hasStatusEffect( 49 ) ||
          player.getStatValue( BaseParam::Strength ) != strength + std::min( strength * 20 / 100, 15u ) )
        return false;
      player.removeSingleStatusEffectById( 49 );
      if( player.getStatValue( BaseParam::Strength ) != strength )
        return false;
      Logger::info( "Potion quality, recovery caps, recasts, ether, elixir, meal persistence and medicine passed" );
      player.resetRecastGroups();
      auto greens = player.addItem( 4868, 2 );
      if( !greens )
        return false;
      use( 4868 );
      if( greens->getStackSize() != 2 || player.battleBuddy().active() )
        return false;
      player.setRewardFlag( static_cast< UnlockEntry >( 18 ) );
      use( 4868 );
      if( greens->getStackSize() != 1 || !player.battleBuddy().active() )
        return false;
      player.resetRecastGroups();
      const auto buddyId = player.battleBuddy().actorId();
      use( 4868 );
      if( greens->getStackSize() != 1 || buddyId != player.battleBuddy().actorId() )
        return false;
      player.battleBuddy().handleCommand( player, Entity::BattleBuddy::Withdraw );
      use( 4868 );
      if( !player.getSlotsOfItemsInInventory( 4868 ).empty() || !player.battleBuddy().active() )
        return false;
      auto& buddy = player.battleBuddy();
      auto onions = player.addItem( 8166, 2 );
      if( !onions || !player.addItem( 7799, 1 ) )
        return false;
      player.resetRecastGroups();
      use( 8166 );
      if( onions->getStackSize() != 2 || buddy.progress().cap != 10 )
        return false;
      buddy.restore( { 0, 10, 10, { 1, 2, 3 } } );
      use( 8166 );
      player.resetRecastGroups();
      use( 8166 );
      if( onions->getStackSize() != 1 || buddy.progress().cap != 11 )
        return false;
      use( 7799 );
      if( !player.getSlotsOfItemsInInventory( 7799 ).empty() || buddy.progress().points() != 55 ||
          buddy.progress().rank != 10 || buddy.progress().cap != 11 )
        return false;
      buddy.restore( {} );
      Logger::info( "Chocobo rank cap and skill reset item consumption passed" );
      player.battleBuddy().handleCommand( player, Entity::BattleBuddy::Withdraw );
      player.resetRecastGroups();
      Logger::info( "Gysahl Greens consumed only for successful summons passed" );
      return true;
    }

    bool checkAdditionalActions()
    {
      using namespace Action::AdditionalActions;
      auto pPlayer = Entity::make_Player();
      auto& player = *pPlayer;
      player.setClassJob( ClassJob::Pugilist );
      player.setLevel( 11 );
      player.setClassJob( ClassJob::Lancer );
      player.setLevel( 50 );
      if( update( player, 0, 0, 59 ) || canUse( player, 90 ) )
        return false;

      player.updateQuestsCompleted( 65591 );
      player.setClassJob( ClassJob::Pugilist );
      player.setLevel( 50 );
      player.setClassJob( ClassJob::Lancer );
      if( !canUse( player, 90 ) || canUse( player, 59 ) || update( player, 0, 0, 90 ) ||
          !update( player, 0, 0, 59 ) || !update( player, 0, 9, 65 ) || update( player, 0, 1, 59 ) ||
          update( player, 1, 256, 1 ) || update( player, 1, 0, 10 ) || update( player, 2, 0, 1 ) ||
          !update( player, 1, 0, 9 ) || !canUse( player, 59 ) || player.getBorrowAction()[ 0 ] != 65 ||
          player.getBorrowAction()[ 9 ] != 59 )
        return false;

      player.setLevelSync( 10 );
      if( canUse( player, 90 ) || canUse( player, 59 ) )
        return false;
      player.setLevelSync( 0 );
      player.setClassJob( ClassJob::Dragoon );
      if( !canUse( player, 90 ) || canUse( player, 59 ) || update( player, 1, 0, 5 ) )
        return false;
      player.setClassJob( ClassJob::Lancer );

      auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      const auto index = Service< Data::ExdData >::ref().getRow< Excel::ClassJob >(
        static_cast< uint8_t >( player.getClass() ) )->data().WorkIndex;
      const auto where = " WHERE CharacterId = 0 AND ClassIdx = " + std::to_string( index );
      auto row = db.queryOne( "SELECT COUNT(*) FROM characlass" + where );
      if( player.getCharacterId() || !row || row->get< uint64_t >( 1 ) )
        return false;

      player.insertDbClass( index, player.getLevel() );
      const auto saved = player.getBorrowAction();
      player.initInventory();
      player.setLookAt( CharaLook::Race, 1 );
      player.setLookAt( CharaLook::Tribe, 1 );
      const bool allocated = player.allocateAttribute( static_cast< uint32_t >( ClassJob::Lancer ), 0, 7 );
      player.updateDbClass();
      player.getBorrowAction().fill( 0 );
      auto fresh = Entity::make_Player();
      fresh->setClassJob( ClassJob::Dragoon );
      const bool loaded = fresh->loadClassData() && fresh->getPhysicalBonus()[ 0 ] == 7;
      const bool restored = player.loadClassData();
      db.execute( "DELETE FROM characlass" + where );
      const bool borrowRestored = player.getBorrowAction() == saved;
      const bool updated = update( player, 0, 9, 0 );
      const bool canUseBorrow = canUse( player, 59 );
      const bool passed = allocated && loaded && restored && borrowRestored && updated && !canUseBorrow;
      if( !passed )
        Logger::error( "Additional action check failed: allocated={} loaded={} restored={} borrow={} update={} canUse={}",
          allocated, loaded, restored, borrowRestored, updated, canUseBorrow );
      return passed;
    }

    bool checkAwards( Entity::Player& player )
    {
      auto& exd = Service< Data::ExdData >::ref();
      for( uint32_t id = 2; id <= 19; ++id )
      {
        const auto slot = static_cast< uint16_t >( id - 2 );
        const auto type = static_cast< CrystalType >( id - 1 );
        auto pStack = player.addItem( id, 3 );
        if( !pStack || pStack->getCategory() != ItemUICategory::Crystal ||
            player.getItemAt( Crystal, slot ) != pStack || player.getCrystal( type ) != 3 )
        {
          Logger::error( "Crystal item {} was not placed in slot {}", id, slot );
          return false;
        }

        player.addCrystal( type, 2 );
        if( player.getCrystal( type ) != 5 || player.addItem( id, pStack->getMaxStackSize() ) ||
            !player.removeItem( id, 4 ) || player.getCrystal( type ) != 1 || player.removeItem( id, 2 ) )
          return false;
      }

      auto& quests = Service< Manager::QuestMgr >::ref();
      std::map< uint32_t, uint32_t > items;
      if( !quests.prepareQuestRewards( player, static_cast< uint16_t >( 65665 ), 0, items ) ||
          items[ 5 ] != 23 || items.count( 6 ) )
        return false;

      // A direct unlock with the same numeric ID as Jump must not grant Jump.
      const auto jump = static_cast< UnlockEntry >( 46 );
      player.updateQuestsCompleted( 66967 );
      if( !player.hasReward( UnlockEntry::ChallengeLog ) || player.hasReward( jump ) )
        return false;
      player.updateQuestsCompleted( static_cast< uint16_t >( 66603 ) );
      if( !player.hasReward( jump ) || player.hasReward( UnlockEntry::AdvancedMateriaMelding ) )
        return false;

      struct Equipment
      {
        EquipSlotCategory category;
        InventoryType container;
      };

      const Equipment slots[] = {
        { CharaMainHand, ArmoryMain }, { MainTwoHandedWeapon, ArmoryMain }, { CharaOffHand, ArmoryOff },
        { CharaHead, ArmoryHead }, { CharaBody, ArmoryBody }, { CharaHands, ArmoryHand },
        { CharaWaist, ArmoryWaist }, { CharaLegs, ArmoryLegs }, { CharaFeet, ArmoryFeet },
        { CharaEars, ArmoryEar }, { CharaNeck, ArmoryNeck }, { CharaWrist, ArmoryWrist },
        { CharaRing, ArmoryRing }, { CharaSoulCrystal, ArmorySoulCrystal }
      };

      uint32_t weapon = 0;
      for( const auto& slot : slots )
      {
        uint32_t id = 0;
        for( uint32_t i = 1; i < 10000; ++i )
        {
          auto pRow = exd.getRow< Excel::Item >( i );
          if( pRow && pRow->data().Slot == slot.category && pRow->data().EquipLevel )
          {
            id = i;
            break;
          }
        }

        const auto freeSlot = player.getFreeContainerSlot( slot.container );
        auto pItem = id ? player.addItem( id ) : nullptr;
        if( !pItem || !Manager::ItemMgr::isArmory( slot.container ) ||
            player.getItemAt( slot.container, freeSlot.second ) != pItem )
        {
          Logger::error( "Equipment category {} failed for item {}", static_cast< uint8_t >( slot.category ), id );
          return false;
        }
        if( slot.category == CharaMainHand )
          weapon = id;
      }

      if( player.getFreeSlotsInBags() != 100 )
        return false;

      auto pPotion = player.addItem( 4551 );
      if( !pPotion || player.getItemAt( Bag0, 0 ) != pPotion )
        return false;

      player.setConfigFlags( HideHead );
      auto pWeapon = player.addItem( weapon );
      if( !pWeapon || player.getItemAt( Bag0, 1 ) != pWeapon )
        return false;

      player.setConfigFlags( StoreNewItemsInArmouryChest );
      while( player.getFreeContainerSlot( ArmoryMain ).second >= 0 )
      {
        if( !player.addItem( weapon ) || player.getItemAt( Bag0, 2 ) )
          return false;
      }

      auto pOverflow = player.addItem( weapon );
      if( !pOverflow || player.getItemAt( Bag0, 2 ) != pOverflow ||
          !player.canReceiveItems( { { weapon, 97 }, { 4551, 1 } } ) ||
          player.canReceiveItems( { { weapon, 98 } } ) || player.canReceiveItems( { { 2, 10000 } } ) )
        return false;

      pOverflow->materia[ 4 ] = { 7, 3 };
      pOverflow->setDurability( 23100 );
      player.writeItem( pOverflow );
      auto pSaved = Service< Manager::ItemMgr >::ref().loadItem( pOverflow->getUId() );
      return pSaved && pSaved->materia[ 4 ].type == 7 && pSaved->materia[ 4 ].grade == 3 &&
             pSaved->getDurability() == 23100;
    }

    bool checkWorkshop( Entity::Player& player )
    {
      auto& exd = Service< Data::ExdData >::ref();
      player.setLoadingComplete( true );
      player.setHp( 100 );
      player.setLookAt( CharaLook::Tribe, 1 );
      player.setTerritoryTypeId( 148 );
      player.setPos( { 65.052f, 9.925f, -237.792f }, false );
      auto equip = [ & ]( ClassJob job ) {
        player.setClassJob( job );
        player.setLevel( 5 );
        for( uint32_t id = 1; id < 6000; ++id )
        {
          auto pData = exd.getRow< Excel::Item >( id );
          if( pData && pData->data().Class == static_cast< uint8_t >( job ) &&
              pData->data().EquipLevel == 1 && Manager::ItemMgr::getCharaEquipSlotCategoryToArmoryId( pData->data().Slot ) == ArmoryMain )
          {
            auto pItem = player.createItem( id, 1 );
            if( !pItem )
              return false;
            pItem->setDurability( 30000 );
            Logger::info( "Testing tool {} on class {}", id, static_cast< uint8_t >( job ) );
            player.updateContainer( GearSet0, MainHand, pItem );
            return true;
          }
        }
        return false;
      };
      if( !equip( ClassJob::Fisher ) )
        return false;
      auto& fishing = player.getQuestByIndex( 0 );
      const auto savedQuest = fishing;
      fishing = Quest( 67662 - 65536, 1, 0 );
      player.setTerritoryTypeId( 137 );
      player.setPos( { 883.f, 21.f, 139.f }, false ); // Ferry landing
      if( !Workshop::handleCommand( player, "!gather 2001889" ) || fishing.getSeq() != 1 || fishing.getUI8BH() )
        return false;
      player.setPos( { 926.f, 21.f, 76.f }, false );
      if( !Workshop::handleCommand( player, "!gather 2001889" ) || fishing.getSeq() != 255 || fishing.getUI8BH() != 1 )
        return false;
      Workshop::logout( player );
      fishing = savedQuest;
      Logger::info( "Privateer haddock catch and ferry boundary passed" );
      if( !equip( ClassJob::Miner ) )
        return false;
      player.setTerritoryTypeId( 140 );
      player.setPos( { 254.751f, 61.861f, 204.8f }, false );
      if( !Workshop::handleCommand( player, "!gather 5106" ) || !player.removeItem( 5106 ) )
        return false;
      Workshop::logout( player );
      player.setTerritoryTypeId( 134 );
      player.setPos( { -294.712f, 33.137f, -579.434f }, false );
      Workshop::handleCommand( player, "!gather 5599" );
      if( !player.getSlotsOfItemsInInventory( 5599 ).empty() )
        return false;
      player.setLevel( 20 );
      if( !Workshop::handleCommand( player, "!gather 5599" ) || !player.removeItem( 5599 ) )
        return false;
      Workshop::logout( player );
      player.setTerritoryTypeId( 148 );
      player.setPos( { 65.052f, 9.925f, -237.792f }, false );
      if( !equip( ClassJob::Botanist ) || !Workshop::handleCommand( player, "!gather 5380" ) ||
          player.getSlotsOfItemsInInventory( 5380 ).empty() )
        return false;
      Logger::info( "Testing gathering recast" );
      Workshop::handleCommand( player, "!gather 5380" );
      Workshop::logout( player );
      if( !equip( ClassJob::Carpenter ) || !Workshop::handleCommand( player, "!craft 1008" ) ||
          !player.getSlotsOfItemsInInventory( 5361 ).empty() || !player.addItem( 5380, 2 ) )
        return false;
      Logger::info( "Testing recipe with sufficient stock" );
      Workshop::startCraft( player, 1, 1008, 2 );
      Workshop::startCraft( player, 4, 1008, 0 );
      if( !player.getSlotsOfItemsInInventory( 5361 ).empty() )
        return false;
      Workshop::startCraft( player, 0, 1008, 0 );
      if( player.getCrystal( WindShard ) || !player.addItem( 5380, 6 ) )
        return false;
      player.addCrystal( WindShard, 2 );
      player.setLevel( 10 );
      const auto now = Common::Util::getTimeMs();
      Workshop::update( player, now + 5000 );
      // A repeated request during a single synthesis recast must not queue a batch.
      Workshop::startCraft( player, 1, 1008, 2 );
      Workshop::update( player, now + 6000 );
      if( player.getCrystal( WindShard ) != 2 )
        return false;
      Workshop::startCraft( player, 1, 1008, 2, now + 7000 );
      Workshop::update( player, now + 9999 );
      if( player.getCrystal( WindShard ) != 2 )
        return false;
      Workshop::update( player, now + 10000 );
      Workshop::cancelCraft( player );
      Workshop::update( player, now + 15000 );
      if( player.getCrystal( WindShard ) != 1 )
        return false;
      Workshop::startCraft( player, 1, 1008, 1, now + 16000 );
      Workshop::update( player, now + 19000 );
      Workshop::logout( player );
      Logger::info( "Quick synthesis recast, partial cancellation and completion passed" );
      Logger::info( "After synthesis: logs {} lumber {} shards {}",
                    player.getSlotsOfItemsInInventory( 5380 ).size(), player.getSlotsOfItemsInInventory( 5361 ).size(),
                    player.getCrystal( WindShard ) );
      player.setGrandCompany( 2 );
      player.addCurrency( CurrencyType::SerpentSeal, 2200 );
      Workshop::handleCommand( player, "!company issuance" );
      Workshop::handleCommand( player, "!company issuance" );
      if( player.getCurrency( CurrencyType::SerpentSeal ) != 2000 || !player.removeItem( 6018 ) )
        return false;
      Workshop::handleCommand( player, "!company promote" );
      Workshop::handleCommand( player, "!company promote" );
      if( player.getGcRankArray()[ 1 ] != 2 || player.getCurrency( CurrencyType::SerpentSeal ) )
        return false;
      Logger::info( "Company issuance, duplicate purchase and seal promotion checks passed" );
      return player.getSlotsOfItemsInInventory( 5380 ).empty() &&
             !player.getSlotsOfItemsInInventory( 5361 ).empty() && !player.getCrystal( WindShard );
    }

    bool checkRelicForge( Entity::Player& player )
    {
      auto forge = Service< Data::ExdData >::ref().getRow< Excel::Level >( 4311940 );
      if( !forge )
        return false;
      Workshop::logout( player );
      player.setClassJob( ClassJob::Warrior );
      player.setLevel( 50 );
      player.setTerritoryTypeId( forge->data().TerritoryType );
      player.setPos( { forge->data().TransX, forge->data().TransY, forge->data().TransZ }, false );
      // Two real grade III melds on the precursor must fit its sockets.
      player.setClassJob( ClassJob::Blacksmith );
      player.setLevel( 50 );
      player.setClassJob( ClassJob::Warrior );
      auto axe = player.createItem( 1810, 1 );
      if( !axe || !player.addItem( 5681, 2 ) || !player.addItem( 5601, 2 ) )
        return false;
      player.updateContainer( GearSet0, MainHand, axe );
      Workshop::handleCommand( player, "!meld 0 5681" );
      Workshop::handleCommand( player, "!meld 0 5681" );
      for( size_t slot = 0; slot < 2; ++slot )
        if( axe->materia[ slot ].type != 17 || axe->materia[ slot ].grade != 2 )
        {
          Logger::error( "Missing grade III meld at slot {}", slot );
          return false;
        }
      player.updateQuestsCompleted( 66655 );
      player.updateContainer( GearSet0, MainHand, player.createItem( 1816, 1 ) );
      player.addCurrency( CurrencyType::Gil, 6000 );
      const auto gil = player.getCurrency( CurrencyType::Gil );
      Workshop::handleCommand( player, "!relicbuy 6268" );
      Workshop::handleCommand( player, "!relicbuy 6268 1" );
      if( player.getCurrency( CurrencyType::Gil ) != gil || Relic::owns( player, 6268 ) )
        return false;
      for( int i = 0; i < 3; ++i )
        Workshop::handleCommand( player, "!relicbuy 6268 2000" );
      if( player.getCurrency( CurrencyType::Gil ) != gil - 6000 || !Relic::owns( player, 6268 ) )
        return false;
      Workshop::handleCommand( player, "!relicupgrade 6259" );
      if( !Relic::owns( player, 6259 ) || Relic::owns( player, 6268 ) || !Relic::owns( player, 1816 ) )
        return false;
      player.updateQuestsCompleted( 66676 );
      if( !player.addItem( 7884 ) )
        return false;
      Workshop::handleCommand( player, "!relicmap" );
      if( Relic::owns( player, 7884 ) || !player.removeItem( 7883, 5 ) )
        return false;

      player.updateQuestsCompleted( 65893 );
      if( Relic::eligible( player, 65893 ) )
        return false;
      player.updateContainer( GearSet0, MainHand, player.createItem( 8651, 1 ) );
      if( !Relic::eligible( player, 65893 ) || !player.addItem( 9506 ) || Relic::eligible( player, 65893 ) )
        return false;
      player.updateQuestsCompleted( 65897 );
      for( auto item : { 9507, 9508, 9509 } )
        if( !player.addItem( item ) )
          return false;
      Workshop::handleCommand( player, "!relicupgrade 9493" );
      if( !Relic::owns( player, 9493 ) || Relic::eligible( player, 65893 ) )
        return false;
      for( auto item : { 9506, 9507, 9508, 9509 } )
        if( Relic::owns( player, item ) )
          return false;
      Logger::info( "Relic quotes, Zenith, daily map, repeat commissions and Zodiac upgrade passed" );
      return true;
    }

    bool checkEquipment( Entity::Player& player )
    {
      // Hard leather skullcap, a level 15 crafted piece with two sockets.
      auto pPiece = player.createItem( 2672, 1 );
      if( !pPiece || !player.addItem( 5604 ) )
        return false;
      pPiece->setDurability( 0 );
      player.updateContainer( GearSet0, Head, pPiece );
      player.addCurrency( CurrencyType::Gil, 5000 );
      Workshop::handleCommand( player, "!repair" );
      Logger::info( "Quoted repair with {} gil and {} condition", player.getCurrency( CurrencyType::Gil ), pPiece->getDurability() );
      if( pPiece->getDurability() || player.getCurrency( CurrencyType::Gil ) != 5000 )
        return false;
      Workshop::handleCommand( player, "!repair all" );
      Logger::info( "After repair {} gil and {} condition", player.getCurrency( CurrencyType::Gil ), pPiece->getDurability() );
      if( pPiece->getDurability() != 30000 || player.getCurrency( CurrencyType::Gil ) != 4970 )
        return false;
      pPiece->setDurability( 15000 );
      Workshop::repairEquipment( player, false, GearSet0, Head, 2672 );
      if( pPiece->getDurability() != 15000 || !player.addItem( 5595 ) )
        return false;
      player.setClassJob( ClassJob::Leatherworker );
      player.setLevel( 5 );
      Workshop::repairEquipment( player, true, GearSet0, Head, 2673 );
      if( pPiece->getDurability() != 15000 )
        return false;
      Workshop::repairEquipment( player, true, GearSet0, Head, 2672 );
      if( pPiece->getDurability() != 45000 || !player.getSlotsOfItemsInInventory( 5595 ).empty() ||
          player.getCurrency( CurrencyType::Gil ) != 4970 )
        return false;
      auto& quest = player.getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( 66176 ), 1, 0 );
      auto pZone = Service< Manager::TerritoryMgr >::ref().getTerritoryByTypeId( 141 );
      if( !pZone )
        return false;
      player.setTerritoryId( pZone->getGuId() );
      player.setTerritoryTypeId( 141 );
      player.setPos( { 115.156f, 31.9002f, -392.182f }, false );
      const auto command = "!meld " + std::to_string( Head ) + " 5604";
      Workshop::handleCommand( player, "!meld " + std::to_string( Head ) + " 0" );
      Workshop::handleCommand( player, command );
      player.updateQuestsCompleted( 66175 );
      Workshop::handleCommand( player, command );
      player.setLevel( 20 );
      Workshop::handleCommand( player, command );
      if( quest.getUI8AL() || player.getSlotsOfItemsInInventory( 5604 ).empty() ||
          !player.addItem( 5599, 8 ) || !player.addItem( 5600 ) )
        return false;
      Workshop::handleCommand( player, command );
      if( quest.getUI8AL() != 1 || quest.getSeq() != 1 )
        return false;
      auto pReloaded = Service< Manager::ItemMgr >::ref().loadItem( pPiece->getUId() );
      Logger::info( "Meld type {} loaded as {} on item level {}", pPiece->materia.front().type,
                    pReloaded ? pReloaded->materia.front().type : 0, pPiece->getItemLevel() );
      if( !pReloaded || pReloaded->getDurability() != 45000 || pReloaded->materia.front().type != 2 ||
          !player.getSlotsOfItemsInInventory( 5604 ).empty() )
        return false;
      player.setPos( { 140.f, 31.9002f, -392.182f }, false );
      if( !player.addItem( 5604 ) )
        return false;
      Workshop::handleCommand( player, command );
      if( quest.getUI8AL() != 1 || !player.getSlotsOfItemsInInventory( 5604 ).empty() )
        return false;
      player.setPos( { 115.156f, 31.9002f, -392.182f }, false );
      for( uint8_t count = 2; count <= 8; ++count )
      {
        if( count % 2 == 0 )
          player.updateContainer( GearSet0, Head, player.createItem( 2672, 1 ) );
        if( !player.addItem( 5604 ) )
          return false;
        Workshop::handleCommand( player, command );
        if( quest.getUI8AL() != count || quest.getSeq() != ( count == 8 ? 255 : 1 ) )
          return false;
      }
      if( !player.getSlotsOfItemsInInventory( 5599 ).empty() || !player.getSlotsOfItemsInInventory( 5600 ).empty() )
        return false;
      player.updateQuestsCompleted( 66176 );
      if( !player.hasReward( UnlockEntry::AdvancedMateriaMelding ) )
        return false;
      Logger::info( "Repair, catalyst consumption, reload and eight local melds passed" );
      return true;
    }

    bool checkAccessoryTabs( Entity::Player& player )
    {
      // Check the 3.3 NormalItem storage IDs independently of the server enum.
      constexpr uint16_t ears = 3207, neck = 3208, wrists = 3209, rings = 3300;
      auto gorget = player.addItem( 4309 );
      auto earrings = player.addItem( 4205 );
      auto wristlets = player.addItem( 4094 );
      auto ring = player.addItem( 4422, 1, true );
      if( !gorget || !earrings || !wristlets || !ring ||
          player.getItemAt( neck, 1 ) != gorget || player.getItemAt( ears, 1 ) != earrings ||
          player.getItemAt( wrists, 1 ) != wristlets || player.getItemAt( rings, 1 ) != ring )
        return false;

      player.moveItem( rings, 1, ears, 3 );
      if( player.swapItem( wrists, 1, rings, 1 ).second >= 0 || player.getItemAt( rings, 1 ) != ring ||
          player.getItemAt( wrists, 1 ) != wristlets || player.getItemAt( ears, 3 ) )
        return false;

      // Keep the correct items from checkAwards in slot zero, reverse the new
      // pair and leave one more HQ gorget with no matching earring to swap.
      auto extra = player.createItem( 4309, 1, true );
      if( !extra )
        return false;
      auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      db.execute( fmt::format( "UPDATE charaiteminventory SET container_1 = {}, container_2 = {} "
                              "WHERE CharacterId = 0 AND storageId = 3207", gorget->getUId(), extra->getUId() ) );
      db.execute( fmt::format( "UPDATE charaiteminventory SET container_1 = {} "
                              "WHERE CharacterId = 0 AND storageId = 3208", earrings->getUId() ) );
      db.execute( fmt::format( "UPDATE charaiteminventory SET container_1 = {} "
                              "WHERE CharacterId = 0 AND storageId = 3209", ring->getUId() ) );
      db.execute( fmt::format( "UPDATE charaiteminventory SET container_1 = {} "
                              "WHERE CharacterId = 0 AND storageId = 3300", wristlets->getUId() ) );
      for( int login = 0; login < 2; ++login )
      {
        auto loaded = Entity::make_Player();
        loaded->initInventory();
        const auto matches = [ & ]( uint16_t tab, uint16_t slot, const ItemPtr& expected ) {
          auto item = loaded->getItemAt( tab, slot );
          return item && expected && item->getUId() == expected->getUId() && item->isHq() == expected->isHq();
        };
        if( !matches( ears, 0, player.getItemAt( ears, 0 ) ) || !matches( neck, 0, player.getItemAt( neck, 0 ) ) ||
            !matches( ears, 1, earrings ) || loaded->getItemAt( ears, 2 ) ||
            !matches( neck, 1, gorget ) || !matches( neck, 2, extra ) ||
            !matches( wrists, 1, wristlets ) || !matches( rings, 1, ring ) )
        {
          Logger::error( "Unexpected saved accessory slots after login {}", login + 1 );
          return false;
        }
      }
      return true;
    }

    bool checkRingSwaps()
    {
      using Network::Packets::WorldPackets::Server::makeSlotUpdate;
      auto player = Entity::make_Player();
      player->initInventory();
      player->setId( 0x10000003 );
      player->setLookAt( CharaLook::Race, 1 );
      player->setLookAt( CharaLook::Tribe, 1 );
      player->setClassJob( ClassJob::Lancer );
      player->setLevel( 30 );
      auto copper = player->getItemAt( 3300, 1 );
      auto gridanian = player->addItem( 4428 );
      if( !copper || !gridanian || player->getItemAt( 3300, 2 ) != gridanian )
        return false;
      player->moveItem( 3300, 1, GearSet0, Ring1 );
      player->moveItem( 3300, 2, GearSet0, Ring2 );
      if( player->getItemAt( GearSet0, Ring1 ) != copper || player->getItemAt( GearSet0, Ring2 ) != gridanian )
        return false;

      player->setConfigFlags( HideHead );
      const auto [ bag, slot ] = player->getFreeBagSlot();
      auto brass = player->addItem( 4430 );
      if( !brass || player->getItemAt( bag, slot ) != brass )
        return false;
      const auto [ tab, index ] = player->swapItem( bag, slot, GearSet0, Ring2 );
      if( tab != 3300 || index != 1 || player->getItemAt( tab, index ) != gridanian ||
          player->getItemAt( GearSet0, Ring1 ) != copper || player->getItemAt( GearSet0, Ring2 ) != brass )
        return false;
      const auto returned = makeSlotUpdate( *player, tab, index, 42 );
      if( returned->data().item.storageId != 3300 || returned->data().item.catalogId != 4428 ||
          makeSlotUpdate( *player, bag, slot, 42 )->data().item.catalogId != 0 )
        return false;

      player->setConfigFlags( StoreNewItemsInArmouryChest );
      while( player->getFreeContainerSlot( 3300 ).second >= 0 )
        if( !player->addItem( 4422 ) )
          return false;
      auto overflow = player->addItem( 4430 );
      return overflow && player->getItemAt( bag, slot ) == overflow &&
             player->swapItem( bag, slot, GearSet0, Ring1 ) == Entity::Player::InvSlotPair{ bag, slot } &&
             player->getItemAt( bag, slot ) == copper && player->getItemAt( GearSet0, Ring1 ) == overflow;
    }

    bool checkGearSets()
  {
    using namespace Network::Packets;
    using namespace Network::Packets::WorldPackets;
    auto player = Entity::make_Player();
    player->initInventory();
    player->setId( 0x10000003 );
    player->setLookAt( CharaLook::Race, 1 );
    player->setLookAt( CharaLook::Tribe, 1 );
    player->setClassJob( ClassJob::Pugilist );
    player->setLevel( 20 );
    player->setClassJob( ClassJob::Gladiator );
    player->setLevel( 20 );
    auto sword = player->createItem( 1601 );
    auto shield = player->createItem( 2219 );
    auto hora = player->createItem( 1680 );
    auto ring = player->createItem( 4422 );
    auto other = player->createItem( 4430 );
    if( !sword || !shield || !hora || !ring || !other )
      return false;
    player->updateContainer( GearSet0, MainHand, sword );
    player->updateContainer( GearSet0, OffHand, shield );
    player->updateContainer( GearSet0, Ring1, ring );
    player->updateContainer( GearSet0, Ring2, other );
    player->updateContainer( ArmoryMain, 8, hora );

    auto manualFailure = []( int line ) {
      Logger::error( "Main hand appearance failed at line {}", line );
      return false;
    };
    // A direct swap must displace an incompatible shield and show both
    // paired weapons on the first update, without stripping compatible rings.
    const auto ringModel = player->getModelForSlot( ModelRing1 );
    if( player->swapItem( ArmoryMain, 8, GearSet0, MainHand ).second != 8 )
      return manualFailure( __LINE__ );
    Server::ModelEquipPacket first( *player );
    if( player->getClass() != ClassJob::Pugilist || player->getEquippedWeapon() != hora ||
        player->getItemAt( ArmoryMain, 8 ) != sword || player->getItemAt( ArmoryOff, 0 ) != shield ||
        player->getItemAt( GearSet0, OffHand ) || first.data().MainWeapon != 0x10009012dULL ||
        first.data().SubWeapon != 0x10009015fULL || player->getItemAt( GearSet0, Ring1 ) != ring ||
        !ringModel || first.data().Equipment[ ModelRing1 ] != ringModel )
      return manualFailure( __LINE__ );
    if( player->swapItem( GearSet0, MainHand, ArmoryMain, 8 ).second < 0 )
      return manualFailure( __LINE__ );
    player->moveItem( ArmoryOff, 0, GearSet0, OffHand );
    auto otherSword = player->createItem( 1602 );
    if( !otherSword )
      return manualFailure( __LINE__ );
    player->updateContainer( ArmoryMain, 9, otherSword );
    if( player->swapItem( ArmoryMain, 9, GearSet0, MainHand ).second < 0 ||
        player->getEquippedWeapon() != otherSword || player->getModelMainWeapon() != otherSword->getModelId1() ||
        player->getItemAt( GearSet0, OffHand ) != shield || player->getModelSubWeapon() != shield->getModelId1() ||
        player->swapItem( ArmoryMain, 9, GearSet0, MainHand ).second < 0 )
      return manualFailure( __LINE__ );
    // A lower-level gathering class cannot retain either ring. Dragging
    // the equipped weapon to a bag slot should put it in that exact slot.
    auto robe = player->createItem( 3018 ); // Hempen Robe, level 12
    const auto bodySlot = player->getFreeContainerSlot( ArmoryBody );
    if( !robe || bodySlot.second < 0 )
      return manualFailure( __LINE__ );
    player->updateContainer( GearSet0, Body, robe );
    if( !player->getModelForSlot( ModelBody ) )
      return manualFailure( __LINE__ );
    auto rod = player->createItem( 2571 );
    const auto bag = player->getFreeBagSlot();
    if( !rod || bag.second < 0 )
      return manualFailure( __LINE__ );
    player->setClassJob( ClassJob::Fisher );
    player->setLevel( 1 );
    player->setClassJob( ClassJob::Gladiator );
    player->updateContainer( bag.first, bag.second, rod );
    if( player->swapItem( GearSet0, MainHand, bag.first, bag.second ).second < 0 )
      return manualFailure( __LINE__ );
    Server::ModelEquipPacket tool( *player );
    if( player->getClass() != ClassJob::Fisher || player->getItemAt( bag.first, bag.second ) != sword ||
        tool.data().MainWeapon != rod->getModelId1() || tool.data().SubWeapon != rod->getModelId2() ||
        player->getItemAt( GearSet0, Body ) || player->getItemAt( ArmoryBody, bodySlot.second ) != robe ||
        tool.data().Equipment[ ModelBody ] ||
        tool.data().Equipment[ ModelRing1 ] || tool.data().Equipment[ ModelRing2 ] ||
        player->getItemAt( GearSet0, Ring1 ) || player->getItemAt( GearSet0, Ring2 ) )
      return manualFailure( __LINE__ );
    if( player->swapItem( GearSet0, MainHand, bag.first, bag.second ).second < 0 )
      return manualFailure( __LINE__ );
    player->moveItem( ArmoryOff, 0, GearSet0, OffHand );
    for( auto piece : { ring, other } )
    {
      auto slots = player->getSlotsOfItemsInInventory( piece->getId() );
      auto found = std::find_if( slots.begin(), slots.end(), [&]( const auto& location ) {
        return player->getItemAt( location.first, location.second ) == piece;
      } );
      if( found == slots.end() )
        return manualFailure( __LINE__ );
      player->moveItem( found->first, found->second, GearSet0, piece == ring ? Ring1 : Ring2 );
    }
    Logger::info( "Direct weapon and tool changes, shield storage, paired models, cleared robe and rings, and same-class swap passed" );

    Network::GameConnection connection( std::make_shared< Network::Hive >(), nullptr );
    Client::FFXIVIpcGearSetEquip set{};
    const auto select = [&]( uint16_t slot, uint16_t tab, int16_t index ) {
      set.storageId[ slot ] = tab;
      set.containerIndex[ slot ] = index;
    };
    const auto equip = [&] {
      FFXIVARR_IPC_HEADER header{};
      header.type = Client::GearSetEquip;
      FFXIVARR_PACKET_RAW packet{};
      packet.data.resize( sizeof( header ) + sizeof( set ) );
      std::memcpy( packet.data.data(), &header, sizeof( header ) );
      std::memcpy( packet.data.data() + sizeof( header ), &set, sizeof( set ) );
      connection.gearSetEquip( packet, *player );
    };
    // Already-equipped references are to the original set, even on a ring swap.
    set.contextId = 254;
    for( int16_t slot = MainHand; slot <= SoulCrystal; ++slot )
      select( slot, GearSet0, slot );
    select( Ring1, GearSet0, Ring2 );
    select( Ring2, GearSet0, Ring1 );
    equip();
    if( player->getItemAt( GearSet0, Ring1 ) != other || player->getItemAt( GearSet0, Ring2 ) != ring )
      return false;

    Server::GearSetPackets swap( *player, { { { GearSet0, Ring1 }, ring }, { { GearSet0, Ring2 }, other } } );
    if( swap.operations.size() != 1 || swap.operations.front()->data().operationType != ITEM_OPERATION_TYPE_SWAPITEM ||
        swap.batch->data().packetNum != 2 || swap.batch->data().operationType != 0x13 )
      return false;

    // The full ring tab from checkRingSwaps forces both displaced rings into bags.
    set.contextId = 1;
    select( MainHand, ArmoryMain, 8 );
    select( OffHand, 9999, -1 );
    select( Ring1, 9999, -1 );
    select( Ring2, 9999, -1 );
    equip();
    const auto hasFists = []( Entity::Player& p ) {
      Server::ModelEquipPacket model( p );
      return model.data().MainWeapon == 0x10009012dULL && model.data().SubWeapon == 0x10009015fULL &&
             !p.getItemAt( GearSet0, OffHand ) && !p.getItemAt( GearSet0, Ring1 ) && !p.getItemAt( GearSet0, Ring2 ) &&
             !p.getModelForSlot( ModelRing1 ) && !p.getModelForSlot( ModelRing2 );
    };
    const auto inBag = [&]( const ItemPtr& item ) {
      for( const auto& [ tab, index ] : player->getSlotsOfItemsInInventory( item->getId() ) )
        if( player->getItemAt( tab, index ) == item )
          return true;
      return false;
    };
    if( !hasFists( *player ) || player->getClass() != ClassJob::Pugilist || player->getEquippedWeapon() != hora ||
        player->getItemAt( ArmoryOff, 0 ) != shield || !inBag( ring ) || !inBag( other ) )
      return false;
    Server::GearSetPackets removal( *player, { { { GearSet0, OffHand }, shield }, { { ArmoryOff, 0 }, nullptr } } );
    if( removal.operations.size() != 1 )
      return false;
    const auto& move = removal.operations.front()->data();
    if( move.operationType != ITEM_OPERATION_TYPE_MOVEITEM || move.srcStorageId != GearSet0 ||
        move.srcContainerIndex != OffHand || move.srcCatalogId != shield->getId() || move.dstStorageId != ArmoryOff ||
        move.dstCatalogId || move.contextId != removal.batch->data().operationId )
      return false;

    auto loaded = Entity::make_Player();
    loaded->initInventory();
    if( !hasFists( *loaded ) )
      return false;

    // Captured 0x146 puts the blunt, unaspected hit before the form change.
    loaded->setId( 0x10000004 );
    for( auto source : { player->getAsChara(), loaded->getAsChara() } )
    {
      auto target = source == player ? loaded->getAsChara() : player->getAsChara();
      for( const auto [ action, form ] : { std::pair{ 7, 0 }, { 53, 108 }, { 54, 109 }, { 56, 107 } } )
      {
        Action::ActionResultBuilder builder( source, action, 1.f, 42, 17 );
        builder.damage( source, target, 12 );
        if( form )
          builder.applyStatusEffectSelf( form, 10000, 0 );
        auto packet = std::static_pointer_cast< Server::EffectPacket1 >( builder.createActionResultPacket( { target } ) );
        source->invalidatePendingImpacts();
        const auto& result = packet->data();
        const auto& effects = result.CalcResult.CalcResultTg;
        if( result.Action != action || result.ActionKey != action || result.RequestId != 17 ||
            result.Target != target->getId() || effects[ 0 ].Type != TypeDamageHp ||
            effects[ 0 ].Arg0 != 3 || effects[ 0 ].Arg1 != 7 ||
            ( form && ( effects[ 1 ].Type != TypeSetStatusMe || effects[ 1 ].Value != form || effects[ 1 ].Flag != 0x80 ) ) )
          return false;
      }
    }

    // A stale request for a missing piece must not strip the current weapon.
    select( MainHand, 9999, -1 );
    equip();
    if( player->getEquippedWeapon() != hora )
      return false;
    select( MainHand, GearSet0, MainHand );
    select( Ring1, ArmoryRing, 0 );
    select( Ring2, ArmoryRing, 0 );
    equip();
    if( !hasFists( *player ) || !player->getItemAt( ArmoryRing, 0 ) )
      return false;
    select( MainHand, ArmoryMain, 8 );
    select( Ring1, 9999, -1 );
    select( Ring2, 9999, -1 );
    equip();
    if( player->getEquippedWeapon() != sword || player->getModelSubWeapon() ||
        player->getItemAt( ArmoryMain, 8 ) != hora || player->getClass() != ClassJob::Gladiator )
      return false;

    // Alternate complete requests without relogging. A stale off-hand
    // reference must not carry a shield or its stats across a class change.
    player->setLevel( 30 );
    auto paladin = Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( static_cast< uint8_t >( ClassJob::Paladin ) );
    if( !paladin )
      return false;
    auto crystal = player->createItem( paladin->data().JobCrystalItemId );
    if( !crystal )
      return false;
    player->updateContainer( ArmorySoulCrystal, 0, crystal );
    for( int round = 0; round < 3; ++round )
    {
      select( MainHand, GearSet0, MainHand );
      select( OffHand, ArmoryOff, 0 );
      select( SoulCrystal, ArmorySoulCrystal, 0 );
      equip();
      if( player->getClass() != ClassJob::Paladin || player->getItemAt( GearSet0, SoulCrystal ) != crystal ||
          player->getItemAt( GearSet0, OffHand ) != shield || player->getItemAt( ArmoryOff, 0 ) ||
          !player->getModelSubWeapon() )
        return false;

      Server::GearSetPackets restored( *player, { { { GearSet0, MainHand }, sword }, { { GearSet0, OffHand }, nullptr },
                                                  { { ArmoryOff, 0 }, shield } } );
      if( restored.clears.size() != 1 || restored.clears.front()->data().item.storageId != ArmoryOff ||
          restored.clears.front()->data().item.catalogId || restored.updates.size() != 3 ||
          restored.updates.back()->data().item.catalogId != shield->getId() ||
          restored.operations.size() != 2 || restored.batch->data().packetNum != 3 ||
          restored.operations.front()->data().srcStorageId != GearSet0 ||
          restored.operations.front()->data().dstStorageId != GearSet0 )
        return false;

      // Reapplying three retained pieces sends two updates per self-swap,
      // one operation batch and one final GearSet0 snapshot.
      select( OffHand, GearSet0, OffHand );
      select( SoulCrystal, GearSet0, SoulCrystal );
      const auto firstSequence = player->getNextInventorySequence() + 1;
      equip();
      if( player->getNextInventorySequence() != firstSequence + 8 || player->getClass() != ClassJob::Paladin )
        return false;

      select( MainHand, ArmoryMain, 8 );
      equip();
      if( !hasFists( *player ) || player->getItemAt( ArmoryOff, 0 ) != shield ||
          player->getItemAt( GearSet0, SoulCrystal ) || player->getItemAt( ArmorySoulCrystal, 0 ) != crystal ||
          player->getStatValue( BaseParam::BlockRate ) || player->getStatValue( BaseParam::BlockStrength ) )
        return false;

      select( OffHand, 9999, -1 );
      select( SoulCrystal, 9999, -1 );
      equip();
      if( player->getEquippedWeapon() != sword || player->getItemAt( ArmoryMain, 8 ) != hora ||
          player->getClass() != ClassJob::Gladiator || player->getModelSubWeapon() )
        return false;
    }

    auto reloaded = Entity::make_Player();
    reloaded->initInventory();
    const auto stored = reloaded->getItemAt( ArmoryOff, 0 );
    const auto storedCrystal = reloaded->getItemAt( ArmorySoulCrystal, 0 );
    return stored && stored->getUId() == shield->getUId() && !reloaded->getItemAt( GearSet0, OffHand ) &&
           storedCrystal && storedCrystal->getUId() == crystal->getUId() && !reloaded->getItemAt( GearSet0, SoulCrystal ) &&
           !reloaded->getModelSubWeapon() && reloaded->getEquippedWeapon() &&
           reloaded->getEquippedWeapon()->getUId() == sword->getUId();
  }

  bool checkLegacyCrystals( Entity::Player& player )
    {
      auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
      const auto fire = player.getItemAt( Crystal, 6 )->getUId();
      const auto ice = player.getItemAt( Crystal, 7 )->getUId();
      auto pOther = player.createItem( 2, 5 );
      if( !pOther )
        return false;

      // Two icons for one Fire Crystal stack, a separate Ice Crystal stack,
      // and a different Fire Shard stack whose destination is already occupied.
      db.execute( fmt::format( "UPDATE charaglobalitem SET stack = IF(itemId = {}, 126, 165) "
                              "WHERE CharacterId = 0 AND itemId IN ({}, {})", fire, fire, ice ) );
      db.execute( "UPDATE charaiteminventory SET container_6 = 0, container_7 = 0 "
                  "WHERE CharacterId = 0 AND storageId = 2001" );
      db.execute( fmt::format( "UPDATE charaiteminventory SET container_3 = {}, container_4 = {}, "
                              "container_5 = {}, container_6 = {} WHERE CharacterId = 0 AND storageId = 0",
                              fire, fire, ice, pOther->getUId() ) );
      for( int login = 0; login < 2; ++login )
      {
        auto pLoaded = Entity::make_Player();
        pLoaded->initInventory();
        auto pBagStack = pLoaded->getItemAt( Bag0, 6 );
        if( pLoaded->getCrystal( FireCrystal ) != 126 || pLoaded->getCrystal( IceCrystal ) != 165 ||
            pLoaded->getItemAt( Crystal, 6 )->getUId() != fire || pLoaded->getItemAt( Crystal, 7 )->getUId() != ice ||
            pLoaded->getItemAt( Bag0, 3 ) || pLoaded->getItemAt( Bag0, 4 ) || pLoaded->getItemAt( Bag0, 5 ) ||
            !pBagStack || pBagStack->getUId() != pOther->getUId() || pBagStack->getStackSize() != 5 ||
            pLoaded->getCrystal( FireShard ) != 1 || !pLoaded->getItemAt( Bag0, 2 ) )
          return false;
      }

      auto row = db.queryOne( "SELECT container_3, container_4, container_5 FROM charaiteminventory "
                              "WHERE CharacterId = 0 AND storageId = 0" );
      return row && !row->get< uint64_t >( 1 ) && !row->get< uint64_t >( 2 ) && !row->get< uint64_t >( 3 );
    }
  }// namespace

  bool testInventory()
  {
    if( !checkOfflineServices() )
    {
      Logger::error( "Offline wishlist or mail page failed" );
      return false;
    }
    if( !checkAdditionalActions() )
    {
      Logger::error( "Cross-class eligibility, swap or attribute database reload failed" );
      return false;
    }

    auto pPlayer = Entity::make_Player();

    // Reserve the unassigned character ID for this fixture only when it is unused.
    auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    auto row = db.queryOne( "SELECT (SELECT COUNT(*) FROM charaglobalitem WHERE CharacterId = 0) + "
                            "(SELECT COUNT(*) FROM charaitemgearset WHERE CharacterId = 0) + "
                          "(SELECT COUNT(*) FROM charaiteminventory WHERE CharacterId = 0)" );
    if( pPlayer->getCharacterId() || !row || row->get< uint64_t >( 1 ) )
      return false;

    db.execute( "INSERT INTO charaiteminventory (CharacterId, storageId) "
                "VALUES (0, 0), (0, 2001), (0, 3207), (0, 3208), (0, 3209), (0, 3300), (0, 3500)" );
    pPlayer->initInventory();
    bool passed = checkStackSplit( *pPlayer );
    if( !passed )
      Logger::error( "Stack split, currency reload or transaction rollback failed" );
    pPlayer->initInventory();
    passed = passed && checkAwards( *pPlayer );
    if( passed && !checkAccessoryTabs( *pPlayer ) )
    {
      Logger::error( "Accessory armoury routing or login repair failed" );
      passed = false;
    }
    if( passed )
    {
      auto pLoaded = Entity::make_Player();
      pLoaded->initInventory();
      for( const auto type : { FireShard, WaterCrystal, WaterCluster } )
      {
        if( pLoaded->getCrystal( type ) != 1 )
          passed = false;
      }
      if( !pLoaded->getItemAt( Bag0, 2 ) || !pLoaded->getItemAt( ArmoryMain, 24 ) )
        passed = false;
      if( !passed )
        Logger::error( "Inventory reload failed" );
    }

    if( passed )
    {
      passed = checkLegacyCrystals( *pPlayer );
      if( !passed )
        Logger::error( "Legacy crystal inventory recovery failed" );
    }

    if( passed )
    {
      pPlayer->setClassJob( ClassJob::Arcanist );
      pPlayer->setLevel( 30 );
      auto pJob = Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( static_cast< uint8_t >( ClassJob::Scholar ) );
      if( !pJob || !pPlayer->isClassJobUnlocked( ClassJob::Arcanist ) ||
          pPlayer->isClassJobUnlocked( ClassJob::Summoner ) || pPlayer->isClassJobUnlocked( ClassJob::Scholar ) ||
          pPlayer->isClassJobUnlocked( static_cast< ClassJob >( 255 ) ) ||
          !pPlayer->addItem( pJob->data().JobCrystalItemId ) || !pPlayer->isClassJobUnlocked( ClassJob::Scholar ) ||
          pPlayer->isClassJobUnlocked( ClassJob::Summoner ) )
      {
        Logger::error( "Shared class level and separate job crystal checks failed" );
        passed = false;
      }
    }

    if( passed && !checkWorkshop( *pPlayer ) )
    {
      Logger::error( "Workshop harvest, cooldown, stock validation or synthesis failed" );
      passed = false;
    }
    if( passed && !checkEquipment( *pPlayer ) )
    {
      Logger::error( "Equipped gear repair or materia melding failed" );
      passed = false;
    }
    if( passed && !checkConsumables( *pPlayer ) )
    {
      Logger::error( "Consumable item actions failed" );
      passed = false;
    }
    if( passed && !checkRelicForge( *pPlayer ) )
    {
      Logger::error( "Relic forge inventory checks failed" );
      passed = false;
    }
    if( passed && !checkRingSwaps() )
    {
      Logger::error( "Equipped ring swap, client slot update or full ring tab fallback failed" );
      passed = false;
    }
    if( passed )
    {
      db.execute( "INSERT INTO charaitemgearset (CharacterId, storageId) VALUES (0, 1000)" );
      db.execute( "INSERT INTO charaiteminventory (CharacterId, storageId) VALUES (0, 3200), (0, 3400)" );
      passed = checkGearSets();
      if( !passed )
        Logger::error( "Gearset switch, empty slots, paired weapon models or equipment reload failed" );
      db.execute( "DELETE FROM charaitemgearset WHERE CharacterId = 0 AND storageId = 1000" );
    }
    db.execute( "DELETE FROM charaiteminventory WHERE CharacterId = 0 AND storageId IN (0, 2001, 3200, 3207, 3208, 3209, 3300, 3400, 3500)" );
    db.execute( "DELETE FROM charaglobalitem WHERE CharacterId = 0" );
    if( passed )
      Logger::info( "Crystal stacks, legacy bag recovery, armoury categories, opt-out, overflow and inventory reload passed" );
    return passed;
  }
}// namespace Sapphire::World::Tests
