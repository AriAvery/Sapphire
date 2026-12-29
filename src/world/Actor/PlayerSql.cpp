#include <set>
#include <sstream>

#include <Common.h>
#include <xiv_offline/OfflineMode.h>
#include <Logging/Logger.h>
#include <Exd/ExdData.h>
#include <Database/DatabaseDef.h>
#include <Service.h>
#include <type_traits>

#include "Action/ItemAction.h"
#include "Network/PacketWrappers/PlayerSetupPacket.h"

#include "Manager/TerritoryMgr.h"
#include "Inventory/Crystal.h"
#include "Inventory/Item.h"
#include "Inventory/ItemContainer.h"
#include "Manager/ItemMgr.h"
#include "Quest/Quest.h"
#include "Quest/QuestRewards.h"
#include <Util/Util.h>

#include "WorldServer.h"

using namespace Sapphire;
using namespace Sapphire::Entity;
using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

bool Player::loadFromDb( uint64_t characterId, bool forLogin )
{
  m_characterId = characterId;

  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_SEL );  

  stmt->set( 1, characterId );
  auto res = db.query( stmt );

  if( !res || !res->next() )
    return false;

  m_id = res->getUInt( "EntityId" );

  auto name = res->getString( "Name" );
  std::strncpy( m_name, name.c_str(), sizeof( m_name ) - 1 );
  m_name[ sizeof( m_name ) - 1 ] = '\0';

  auto zoneId = res->getUInt( "TerritoryType" );
  m_territoryId = res->getUInt( "TerritoryId" );
  m_prevTerritoryTypeId = res->getUInt( "OTerritoryType" );
  m_prevTerritoryId = res->getUInt( "OTerritoryId" );

  // Position
  m_pos.x = res->getFloat( "PosX" );
  m_pos.y = res->getFloat( "PosY" );
  m_pos.z = res->getFloat( "PosZ" );
  setRot( res->getFloat( "PosR" ) );

  m_prevPos.x = res->getFloat( "OPosX" );
  m_prevPos.y = res->getFloat( "OPosY" );
  m_prevPos.z = res->getFloat( "OPosZ" );
  m_prevRot = res->getFloat( "OPosR" );

  m_territoryTypeId = zoneId;

  // Model
  auto custom = res->getBlobVector( "Customize" );
  const auto copyLen = std::min( custom.size(), sizeof( m_customize ) );
  std::memcpy( m_customize, custom.data(), copyLen );
  if( custom.size() != sizeof( m_customize ) )
    Logger::error( "Invalid Customize blob size for character#{}", m_characterId );

  // Minimal info

  m_guardianDeity = res->getUInt8( "GuardianDeity" );
  m_birthDay = res->getUInt8( "BirthDay" );
  m_birthMonth = res->getUInt8( "BirthMonth" );
  m_status = static_cast< ActorStatus >( res->getUInt( "Status" ) );
  m_emoteMode = res->getUInt( "EmoteModeType" );

  m_activeTitle = res->getUInt16( "ActiveTitle" );

  m_class = static_cast< ClassJob >( res->getUInt( "Class" ) );
  m_homePoint = res->getUInt8( "Homepoint" );
  m_firstClass = static_cast< ClassJob >( res->getUInt( "FirstClass" ) );

  // Additional data
  m_voice = res->getUInt8( "Voice" );
  m_startTown = res->getUInt8( "StartTown" );
  m_playTime = res->getUInt( "TotalPlayTime" );
  m_restedExp.restore( res->getUInt( "RestPoint" ), 0, 0, false );

  m_bNewGame = res->getBoolean( "IsNewGame" );
  m_bNewAdventurer = res->getBoolean( "IsNewAdventurer" );
  m_openingSequence = res->getUInt8( "OpeningSequence" );

  // check if opening sequence should be skipped
  auto& server = Common::Service< World::WorldServer >::ref();
  auto skipOpening = server.getConfig().skipOpening;
  if( m_openingSequence < 2 && skipOpening )
    m_openingSequence = 2;

  m_gc = res->getUInt8( "GrandCompany" );
  m_cfPenaltyUntil = res->getUInt( "CFPenaltyUntil" );
  m_activeTitle = res->getUInt16( "ActiveTitle" );

  m_gmRank = res->getUInt8( "GMRank" );

  m_equippedMannequin = res->getUInt8( "EquippedMannequin" );

  m_configFlags = res->getUInt8( "EquipDisplayFlags" );

  m_pose = res->getUInt8( "Pose" );

  // Blobs

  auto howTo = res->getBlobVector( "HowTo" );
  memcpy( reinterpret_cast< char* >( m_howTo.data() ), howTo.data(), howTo.size() );

  auto questCompleteFlags = res->getBlobVector( "QuestCompleteFlags" );
  m_questCompleteFlags.fill( 0 );
  std::copy_n( questCompleteFlags.begin(), std::min( questCompleteFlags.size(), m_questCompleteFlags.size() ),
               m_questCompleteFlags.begin() );

  const auto questTracking = res->getBlobVector( "QuestTracking" );

  auto aetheryte = res->getBlobVector( "Aetheryte" );
  memcpy( reinterpret_cast< char* >( m_aetheryte.data() ), aetheryte.data(), aetheryte.size() );

  m_buddyName = res->getString( "BuddyName" );
  const auto buddyByte = [&]( const char* field ) { return static_cast< uint8_t >( res->getUInt( field ) ); };
  m_battleBuddy.restore( { res->getUInt( "BuddyExp" ), buddyByte( "BuddyRank" ), buddyByte( "BuddyCap" ),
                            { buddyByte( "BuddyDefender" ), buddyByte( "BuddyAttacker" ), buddyByte( "BuddyHealer" ) } } );
  const auto stands = res->getBlobVector( "ChocoboTaxiStands" );
  if( stands.size() == m_chocoboTaxiStands.size() )
    std::copy( stands.begin(), stands.end(), m_chocoboTaxiStands.begin() );

  const auto dutyUnlocks = res->getBlobVector( "DutyUnlocks" );
  const auto entries = res->getBlobVector( "LeveJournal" );
  const auto history = res->getBlobVector( "LeveHistory" );
  m_leveJournal.load( { entries.begin(), entries.end() }, { history.begin(), history.end() },
                      res->getUInt( "LeveRefresh" ), res->getUInt( "LeveAllowances" ) );
  const auto dutyClears = res->getBlobVector( "DutyClears" );
  m_dutyProgress.load( { dutyUnlocks.begin(), dutyUnlocks.end() }, { dutyClears.begin(), dutyClears.end() } );

  const auto unlocks = res->getBlobVector( "Unlocks" );
  m_unlocks.fill( 0 );
  std::copy_n( unlocks.begin(), std::min( unlocks.size(), m_unlocks.size() ), m_unlocks.begin() );

  // Restore permanent unlocks from older saves before the initial character packet.
  // Never replay the quest, inventory rewards or completion notifications.
  for( const auto& [ id, pQuest ] : Common::Service< Data::ExdData >::ref().getRows< Excel::Quest >() )
  {
    if( !isQuestCompleted( id ) )
      continue;

    for( auto flag : World::QuestRewards::getUnlocks( pQuest->data().Reward ) )
    {
      uint16_t index;
      uint8_t value;
      Common::Util::valueToFlagByteIndexValue( static_cast< uint16_t >( flag ), value, index );
      m_unlocks[ index ] |= value;
    }
  }

  auto discovery = res->getBlobVector( "Discovery" );
  memcpy( reinterpret_cast< char* >( m_discovery.data() ), discovery.data(), discovery.size() );

  auto titleList = res->getBlobVector( "TitleList" );
  memcpy( reinterpret_cast< char* >( m_titleList.data() ), titleList.data(), titleList.size() );

  auto minionGuide = res->getBlobVector( "Minions" );
  memcpy( reinterpret_cast< char* >( m_minionGuide.data() ), minionGuide.data(), minionGuide.size() );

  auto mountGuide = res->getBlobVector( "Mounts" );
  memcpy( reinterpret_cast< char* >( m_mountGuide.data() ), mountGuide.data(), mountGuide.size() );

  auto orchestrion = res->getBlobVector( "Orchestrion" );
  memcpy( reinterpret_cast< char* >( m_orchestrion.data() ), orchestrion.data(), orchestrion.size() );

  auto gcRank = res->getBlobVector( "GrandCompanyRank" );
  memcpy( m_gcRank.data(), gcRank.data(), gcRank.size() );

  // Stats
  m_hp = res->getUInt( "Hp" );
  m_mp = res->getUInt( "Mp" );
  m_tp = res->getUInt( "Tp" );
  m_mount = res->getUInt8( "Mount" );
  const World::Action::ItemAction::SavedMeal meal{ res->getUInt16( "MealParam" ), res->getUInt( "MealRemainingMs" ) };
  res.reset();

  if( !loadTribalJournal() || !loadActiveQuests() || !loadClassData() || !loadSearchInfo() || !loadHuntingLog() || !loadFriendList() || !loadBlacklist() || !loadAchievements() )
  {
    Logger::error( "chara#{0} data corrupt!", m_characterId );
  }

  m_questTracking.restore( questTracking.data(), questTracking.size(), [this]( auto slot ) {
    return m_quests[ slot ].getId() != 0;
  } );
  m_dutyProgress.restore( *this );
  initInventory();

  m_maxHp = getMaxHp();
  m_maxMp = getMaxMp();

  m_lastTickTime = 0;

  // The startup cache loads every character before the world is ready.
  if( forLogin )
    World::Action::ItemAction::restoreMeal( *this, meal );
  calculateStats();

  if( m_bNewGame )
  {
    m_bNewGame = false;
    m_hp = getMaxHp();
    m_mp = getMaxMp();
    m_tp = 1000;
  }

  if( m_hp == 0 )
    m_status = ActorStatus::Dead;

  syncLastDBWrite();

  return true;
}

bool Player::loadTribalJournal()
{
  m_tribalJournal = {};
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto result = db.query( fmt::format( "SELECT * FROM charatribaljournal WHERE CharacterId = {}", m_characterId ) );
  if( !result )
    return false;
  if( result->next() )
  {
    auto& journal = m_tribalJournal;
    journal.reputation = { static_cast< uint16_t >( result->getUInt( "Amaljaa" ) ), static_cast< uint16_t >( result->getUInt( "Sylph" ) ),
                           static_cast< uint16_t >( result->getUInt( "Kobold" ) ), static_cast< uint16_t >( result->getUInt( "Sahagin" ) ),
                           static_cast< uint16_t >( result->getUInt( "Ixal" ) ) };
    journal.day = result->getUInt( "ResetDay" );
    journal.morbidTurnInDay = result->getUInt( "MorbidTurnInDay" );
    std::istringstream input( result->getString( "Accepted" ) );
    uint16_t quest;
    while( input >> quest )
      if( !journal.accept( quest, journal.day ) )
        return false;
    if( !input.eof() )
      return false;
  }
  return true;
}

void Player::saveTribalJournal() const
{
  if( !m_characterId )
    return;
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  std::ostringstream ids;
  for( auto quest : m_tribalJournal.accepted )
    if( quest )
      ids << quest << ' ';
  const auto& rep = m_tribalJournal.reputation;
  db.directExecute( fmt::format(
    "REPLACE INTO charatribaljournal (CharacterId, ResetDay, Accepted, Amaljaa, Sylph, Kobold, Sahagin, Ixal, MorbidTurnInDay) "
    "VALUES ({}, {}, '{}', {}, {}, {}, {}, {}, {})", m_characterId, m_tribalJournal.day,
    ids.str(), rep[ 0 ], rep[ 1 ], rep[ 2 ], rep[ 3 ], rep[ 4 ], m_tribalJournal.morbidTurnInDay ) );
}

bool Player::loadActiveQuests()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_SEL_QUEST );

  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );
  if( !res )
    return false;

  m_questNotices = {};
  for( size_t idx = 0; idx < 30; ++ idx )
    m_quests[ idx ] = World::Quest();

  while( res->next() )
  {
    auto slotId = res->getUInt8( 2 );
    if( slotId >= m_quests.size() )
      continue;

    auto quest = World::Quest( res->getUInt16( 3 ), res->getUInt8( 4 ), res->getUInt8( 5 ) );
    quest.setUI8A( res->getUInt8( 6 ) );
    quest.setUI8B( res->getUInt8( 7 ) );
    quest.setUI8C( res->getUInt8( 8 ) );
    quest.setUI8D( res->getUInt8( 9 ) );
    quest.setUI8E( res->getUInt8( 10 ) );
    quest.setUI8F( res->getUInt8( 11 ) );
    if( !quest.getId() || !quest.getSeq() || hasQuest( quest.getId() ) || m_quests[ slotId ].getId() )
    {
      Logger::warn( "Ignoring invalid quest {} in slot {} for character {}", quest.getId(), slotId, m_characterId );
      continue;
    }
    m_quests[ slotId ] = quest;
    m_questNotices[ slotId ].reset( quest.getId(), quest.getSeq() );
  }

  return true;

}

bool Player::loadAchievements()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_ACHIEV_SEL );

  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );
  if( !res )
    return false;

  while( res->next() )
  {
    auto unlock = res->getBlobVector( "UnlockList" );
    auto progressData = res->getBlobVector( "ProgressData" );
    auto history = res->getBlobVector( "HistoryList" );

    // todo: throw this in util (used in LS etc)
    auto func = []( std::unordered_map< uint32_t, uint32_t >& outData, std::vector< char >& inData )
    {
      if( !inData.empty() )
      {
        size_t entryCount = inData.size() / sizeof( uint32_t );
        

        for( auto i = 0; i < entryCount; ++i )
        {
          auto key = *reinterpret_cast< const uint32_t* >( &inData[ i * 4 ] );
          i += 1;
          auto val = *reinterpret_cast< const uint32_t* >( &inData[ i * 4 ] );
          outData[ key ] = val;
        }
      }
    };

    std::unordered_map< uint32_t, uint32_t > progressMap;
    func( progressMap, progressData );
    
    memcpy( reinterpret_cast< char* >( m_achievementData.unlockList.data() ), unlock.data(), unlock.size() );
    m_achievementData.progressData = progressMap;
    memcpy( reinterpret_cast< char* >( m_achievementData.history.data() ), history.data(), history.size() );
  }

  return true;
}

bool Player::loadClassData()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  // ClassIdx, Exp, Lvl, BorrowAction, PhysicalBonus, DesynthesisSkill
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_CLASS_SEL );
  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );
  if( !res )
    return false;

  constexpr uint16_t firstCraftIndex = 7; // Carpenter through Culinarian occupy work indices 7 through 14.
  m_desynthesisSkills.fill( 0 );
  while( res->next() )
  {
    auto index = res->getUInt16( 1 );
    if( index >= m_classArray.size() || index >= m_expArray.size() || index >= m_borrowActions.size() )
      continue;

    auto exp = res->getUInt( 2 );
    auto lvl = res->getUInt8( 3 );
    auto borrowAction = res->getBlobVector( "BorrowAction" );
    auto points = res->getBlobVector( "PhysicalBonus" );
    auto& bonus = m_physicalBonuses[ index ];
    bonus.fill( 0 );
    if( points.size() == bonus.size() )
      std::copy( points.begin(), points.end(), bonus.begin() );

    m_classArray[ index ] = lvl;
    m_expArray[ index ] = exp;
    if( index >= firstCraftIndex && index < firstCraftIndex + m_desynthesisSkills.size() )
    {
      m_desynthesisSkills[ index - firstCraftIndex ] = res->getUInt16( 6 );
    }

    auto& actions = m_borrowActions[ index ];
    actions.fill( 0 );
    if( !borrowAction.empty() )
      std::memcpy( actions.data(), borrowAction.data(), std::min( borrowAction.size(), sizeof( actions ) ) );
  }

  return true;
}

bool Player::loadSearchInfo()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_SEL_SEARCHINFO );
  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );

  if( !res || !res->next() )
  {
    Logger::error( "Failed to load search info for character#{}", m_characterId );
    return false;
  }

  m_searchSelectClass = res->getUInt8( 2 );
  m_searchSelectRegion = res->getUInt8( 3 );

  // todo: internally use an std::string instead of a char[]
  auto searchMessage = res->getString( 4 );
  std::memset( m_searchMessage, 0, sizeof( m_searchMessage ) );
  std::copy_n( searchMessage.data(), std::min( searchMessage.size(), sizeof( m_searchMessage ) - 1 ), m_searchMessage );

  return true;
}


bool Player::loadHuntingLog()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_MONSTERNOTE_SEL );
  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );

  if( !res || !res->next() )
  {
    Logger::error( "Failed to load hunting log data for character#{}", m_characterId );
    return false;
  }

  for( auto i = 0; i < 12; ++i )
  {
    std::string catStr = fmt::format( "Category_{}", i );
    auto cat = res->getBlobVector( catStr );
    m_huntingLogEntries[i].rank = cat[0];
    memcpy( reinterpret_cast< char* >( m_huntingLogEntries[i].entries ), cat.data() + 1, cat.size() - 1 );
  }
  return true;
}

void Player::updateSql()
{
  ////// Update player data
  updateDbChara();

  ////// Searchinfo
  updateDbSearchInfo();

  ////// QUESTS
  updateDbAllQuests();

  ////// Class
  updateDbClass();

  ////// MonterNote
  updateDbMonsterNote();

  ////// FriendList
  updateDbFriendList();

  ////// Blacklist
  updateDbBlacklist();

  ////// Achievement
  updateDbAchievement();

  ///// Store last write
  syncLastDBWrite();
}

void Player::updateDbChara() const
{
  auto& db = Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  /*"Hp 1, Mp 2, Tp 3, Gp 4, Mode 5, Mount 6, InvincibleGM 7, Voice 8, "
  "Customize 9, ModelMainWeapon 10, ModelSubWeapon 11, ModelSystemWeapon 12, "
  "ModelEquip 13, EmoteModeType 14, Language 15, IsNewGame 16, IsNewAdventurer 17, "
  "TerritoryType 18, TerritoryId 19, PosX 20, PosY 21, PosZ 22, PosR 23, "
  "OTerritoryType 24, OTerritoryId 25, OPosX 26, OPosY 27, OPosZ 28, OPosR 29, "
  "Class 30, Status 31, TotalPlayTime 32, HomePoint 33, FavoritePoint 34, RestPoint 35, "
  "ActiveTitle 36, TitleList 37, Achievement 38, Aetheryte 39, HowTo 40, Minions 41, Mounts 42, Orchestrion 43, "
  "EquippedMannequin 44, ConfigFlags 45, QuestCompleteFlags 46, OpeningSequence 47, "
  "QuestTracking 48, GrandCompany 49, GrandCompanyRank 50, Discovery 51, GMRank 52, Unlocks 53, "
  "CFPenaltyUntil 54, Pose 55, DutyUnlocks 56, DutyClears 57, ChocoboTaxiStands 58, "
  "LeveJournal 59, LeveHistory 60, LeveRefresh 61, LeveAllowances 62, BuddyName 63, buddy progress 64-69, "
  "MealParam 70, MealRemainingMs 71, CharacterId 72"*/

  auto stmt = db.getPreparedStatement( Db::CHARA_UP );

  stmt->setInt( 1, getHp() );
  stmt->setInt( 2, getMp() );
  stmt->setInt( 3, getTp() ); // TP
  stmt->setInt( 4, 0 ); // GP
  stmt->setInt( 5, 0 ); // Mode
  stmt->setUInt( 6, m_mount ); // Mount
  stmt->setInt( 7, 0 ); // InvicibleGM
  stmt->setInt( 8, m_voice );

  std::vector< uint8_t > customVec( sizeof( m_customize ) );
  std::memcpy( customVec.data(), m_customize, sizeof( m_customize ) );
  stmt->setBinary( 9, customVec );

  stmt->setInt64( 10, m_modelMainWeapon );
  stmt->setInt64( 11, m_modelSubWeapon );
  stmt->setInt64( 12, m_modelSystemWeapon );

  std::vector< uint8_t > modelVec( sizeof( m_modelEquip ) );
  std::memcpy( modelVec.data(), m_modelEquip, sizeof( m_modelEquip ) );
  stmt->setBinary( 13, modelVec );

  stmt->setInt( 14, m_emoteMode ); // EmodeModeType
  stmt->setInt( 15, 0 ); // Language

  stmt->setInt( 16, static_cast< uint32_t >( m_bNewGame ) );
  stmt->setInt( 17, static_cast< uint32_t >( m_bNewAdventurer ) );

  stmt->setInt( 18, m_territoryTypeId ); // TerritoryType
  stmt->setInt( 19, m_territoryId ); // TerritoryId
  stmt->setDouble( 20, m_pos.x );
  stmt->setDouble( 21, m_pos.y );
  stmt->setDouble( 22, m_pos.z );
  stmt->setDouble( 23, getRot() );

  stmt->setInt( 24, m_prevTerritoryTypeId ); // OTerritoryType
  stmt->setInt( 25, m_prevTerritoryId ); // OTerritoryId
  stmt->setDouble( 26, m_prevPos.x );
  stmt->setDouble( 27, m_prevPos.y );
  stmt->setDouble( 28, m_prevPos.z );
  stmt->setDouble( 29, m_prevRot );

  stmt->setInt( 30, static_cast< uint8_t >( getClass() ) );
  stmt->setInt( 31, static_cast< uint8_t >( getStatus() ) );
  stmt->setInt( 32, m_playTime );
  stmt->setInt( 33, m_homePoint );

  stmt->setBinary( 34, { 0, 0, 0 } ); // FavoritePoint
  stmt->setUInt( 35, getRestPoint() );
  stmt->setInt( 36, m_activeTitle ); // ActiveTitle

  std::vector< uint8_t > titleListVec( sizeof( m_titleList ) );
  std::memcpy( titleListVec.data(), m_titleList.data(), m_titleList.size() );
  stmt->setBinary( 37, titleListVec );

  std::vector< uint8_t > aetheryteVec( m_aetheryte.size() );
  std::memcpy( aetheryteVec.data(), m_aetheryte.data(), m_aetheryte.size() );
  stmt->setBinary( 38, aetheryteVec );

  std::vector< uint8_t > howToVec( sizeof( m_howTo ) );
  std::memcpy( howToVec.data(), m_howTo.data(), m_howTo.size() );
  stmt->setBinary( 39, howToVec );

  std::vector< uint8_t > minionsVec( sizeof( m_minionGuide ) );
  std::memcpy( minionsVec.data(), m_minionGuide.data(), m_minionGuide.size() );
  stmt->setBinary( 40, minionsVec );

  std::vector< uint8_t > mountsVec( sizeof( m_mountGuide ) );
  std::memcpy( mountsVec.data(), m_mountGuide.data(), m_mountGuide.size() );
  stmt->setBinary( 41, mountsVec );

  std::vector< uint8_t > orchestrionVec( m_orchestrion.size() );
  std::memcpy( orchestrionVec.data(), m_orchestrion.data(), m_orchestrion.size() );
  stmt->setBinary( 42, orchestrionVec );

  stmt->setInt( 43, m_equippedMannequin ); // EquippedMannequin

  stmt->setInt( 44, 0 ); // DisplayFlags
  std::vector< uint8_t > questCompleteVec( m_questCompleteFlags.size() );
  std::memcpy( questCompleteVec.data(), m_questCompleteFlags.data(), m_questCompleteFlags.size() );
  stmt->setBinary( 45, questCompleteVec );

  stmt->setInt( 46, m_openingSequence );

  auto questTrackerVec = m_questTracking.save();
  stmt->setBinary( 47, questTrackerVec );

  stmt->setInt( 48, m_gc ); // DisplayFlags

  stmt->setBinary( 49, { m_gcRank[ 0 ], m_gcRank[ 1 ], m_gcRank[ 2 ] } );

  std::vector< uint8_t > discoveryVec( m_discovery.size() );
  std::memcpy( discoveryVec.data(), m_discovery.data(), m_discovery.size() );
  stmt->setBinary( 50, discoveryVec );

  stmt->setInt( 51, m_gmRank );

  stmt->setInt( 52, m_configFlags );

  std::vector< uint8_t > unlockVec( m_unlocks.size() );
  std::memcpy( unlockVec.data(), m_unlocks.data(), m_unlocks.size() );
  stmt->setBinary( 53, unlockVec );

  stmt->setInt( 54, m_cfPenaltyUntil );

  stmt->setInt( 55, m_pose );

  const auto& unlocks = m_dutyProgress.unlocks();
  const auto& clears = m_dutyProgress.clears();
  stmt->setBinary( 56, std::vector< uint8_t >( unlocks.begin(), unlocks.end() ) );
  stmt->setBinary( 57, std::vector< uint8_t >( clears.begin(), clears.end() ) );
  stmt->setBinary( 58, std::vector< uint8_t >( m_chocoboTaxiStands.begin(), m_chocoboTaxiStands.end() ) );
  stmt->setBinary( 59, m_leveJournal.saveSlots() );
  stmt->setBinary( 60, std::vector< uint8_t >( m_leveJournal.completed.begin(), m_leveJournal.completed.end() ) );
  stmt->setUInt( 61, m_leveJournal.lastRefresh );
  stmt->setUInt( 62, m_leveJournal.allowances );
  stmt->setString( 63, m_buddyName );
  const auto& buddy = m_battleBuddy.progress();
  stmt->setUInt( 64, buddy.exp );
  stmt->setUInt( 65, buddy.rank );
  stmt->setUInt( 66, buddy.cap );
  for( size_t i = 0; i < buddy.skills.size(); ++i )
    stmt->setUInt( 67 + i, buddy.skills[ i ] );
  const auto meal = World::Action::ItemAction::saveMeal( *this );
  stmt->setUInt( 70, meal.param );
  stmt->setUInt( 71, meal.remainingMs );
  stmt->setUInt64( 72, m_characterId );

  db.execute( stmt );
}

void Player::updateDbClass() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast<uint8_t>( getClass() ) )->data().WorkIndex;
  auto& borrowAction = m_borrowActions[ classJobIndex ];

  const auto& bonus = m_physicalBonuses[ classJobIndex ];
  auto stmtS = db.getPreparedStatement( Db::CHARA_CLASS_UP );
  stmtS->setInt( 1, getCurrentExp() );
  stmtS->setInt( 2, getLevel() );

  std::vector< uint8_t > borrowActionVec( sizeof( borrowAction ) );
  std::memcpy( borrowActionVec.data(), borrowAction.data(), borrowActionVec.size() );
  stmtS->setBinary( 3, borrowActionVec );
  std::vector< uint8_t > bonusVec( bonus.begin(), bonus.end() );
  stmtS->setBinary( 4, bonusVec );
  stmtS->setUInt64( 5, m_characterId );
  stmtS->setInt( 6, classJobIndex );
  db.execute( stmtS );
}

void Player::updateDbMonsterNote()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  // Category_0-11
  auto stmt = db.getPreparedStatement( Db::CHARA_MONSTERNOTE_UP );
  //std::array< std::vector< uint8_t >, 12 > vectors;
  std::vector< uint8_t > vector( 41 );
  for( uint8_t i = 0; i < m_huntingLogEntries.size(); ++i )
  {
    vector[ 0 ] = m_huntingLogEntries[ i ].rank;

    std::memcpy( &vector[ 1 ], reinterpret_cast< uint8_t* >( m_huntingLogEntries[ i ].entries ), 40 );
    stmt->setBinary( i + 1, vector );
  }
  stmt->setUInt64( 13, m_characterId );
  db.execute( stmt );
}

void Player::updateDbFriendList()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  auto stmt = db.getPreparedStatement( Db::CHARA_FRIENDLIST_UP );

  std::vector< uint8_t > friendIds( 1600 );
  std::vector< uint8_t > inviteIds( 1600 );

  std::memcpy( friendIds.data(), m_friendList.data(), 1600 );
  std::memcpy( inviteIds.data(), m_friendInviteList.data(), 1600 );
  stmt->setBinary( 1, friendIds );
  stmt->setBinary( 2, inviteIds );
  stmt->setUInt64( 3, m_characterId );
  db.execute( stmt );
}


void Player::updateDbBlacklist()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  auto stmt = db.getPreparedStatement( Db::CHARA_BLACKLIST_UP );

  std::vector< uint8_t > blIds( 1600 );

  std::memcpy( blIds.data(), m_blacklist.data(), 1600 );
  stmt->setBinary( 1, blIds );
  stmt->setUInt64( 2, m_characterId );
  db.execute( stmt );
}

void Player::updateDbAchievement()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  auto stmt = db.getPreparedStatement( Db::CHARA_ACHIEV_UP );

  std::vector< uint32_t > flattenMap;
  flattenMap.reserve( m_achievementData.progressData.size() * 2 );
  for( const auto& [ key, val ] : m_achievementData.progressData )
  {
    flattenMap.push_back( key );
    flattenMap.push_back( val );
  }

  std::vector< uint8_t > unlockList( sizeof( uint8_t ) * m_achievementData.unlockList.size() );
  std::vector< uint8_t > progressList( sizeof( uint32_t ) * flattenMap.size() );
  std::vector< uint8_t > history( sizeof( uint16_t ) * m_achievementData.history.size() );

  std::memcpy( unlockList.data(), m_achievementData.unlockList.data(), unlockList.size() );
  std::memcpy( progressList.data(), flattenMap.data(), progressList.size() );
  std::memcpy( history.data(), m_achievementData.history.data(), history.size() );

  stmt->setBinary( 1, unlockList );
  stmt->setBinary( 2, progressList );
  stmt->setBinary( 3, history );
  stmt->setUInt64( 4, m_characterId );
  db.execute( stmt );
}


void Player::insertDbClass( const uint8_t classJobIndex, uint8_t level ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmtClass = db.getPreparedStatement( Db::CHARA_CLASS_INS );
  auto& borrowAction = m_borrowActions[ classJobIndex ];

  stmtClass->setUInt64( 1, m_characterId );
  stmtClass->setInt( 2, classJobIndex );
  stmtClass->setInt( 3, 0 );
  stmtClass->setInt( 4, level );
  std::vector< uint8_t > borrowActionVec( sizeof( borrowAction ) );
  std::memcpy( borrowActionVec.data(), borrowAction.data(), borrowActionVec.size() );
  stmtClass->setBinary( 5, borrowActionVec );
  db.directExecute( stmtClass );
}

void Player::updateDbSearchInfo() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmtS = db.getPreparedStatement( Db::CHARA_SEARCHINFO_UP_SELECTCLASS );
  stmtS->setInt( 1, m_searchSelectClass );
  stmtS->setUInt64( 2, m_characterId );
  db.execute( stmtS );

  auto stmtS1 = db.getPreparedStatement( Db::CHARA_SEARCHINFO_UP_SELECTREGION );
  stmtS1->setInt( 1, m_searchSelectRegion );
  stmtS1->setUInt64( 2, m_characterId );
  db.execute( stmtS1 );

  auto stmtS2 = db.getPreparedStatement( Db::CHARA_SEARCHINFO_UP_SEARCHCOMMENT );
  stmtS2->setString( 1, std::string( m_searchMessage ) );
  stmtS2->setUInt64( 2, m_characterId );
  db.execute( stmtS2 );
}

void Player::updateDbAllQuests() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  for( int32_t i = 0; i < 30; i++ )
  {
    if( m_quests[ i ].getId() == 0 )
      continue;

    auto stmtS3 = db.getPreparedStatement( Db::CHARA_QUEST_UP );
    stmtS3->setInt( 1, m_quests[ i ].getSeq() );
    stmtS3->setInt( 2, m_quests[ i ].getFlags() );
    stmtS3->setInt( 3, m_quests[ i ].getUI8A() );
    stmtS3->setInt( 4, m_quests[ i ].getUI8B() );
    stmtS3->setInt( 5, m_quests[ i ].getUI8C() );
    stmtS3->setInt( 6, m_quests[ i ].getUI8D() );
    stmtS3->setInt( 7, m_quests[ i ].getUI8E() );
    stmtS3->setInt( 8, m_quests[ i ].getUI8F() );
    // todo: do we remove this col from the db? was padding but now unused in 2.x
    stmtS3->setInt( 9, 0 );
    stmtS3->setUInt64( 10, m_characterId );
    stmtS3->setInt( 11, m_quests[ i ].getId() );
    db.execute( stmtS3 );

  }
}

void Player::deleteDbQuest( uint16_t questId ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::CHARA_QUEST_DEL );
  stmt->setUInt64( 1, m_characterId );
  stmt->setInt( 2, questId );
  db.execute( stmt );
}

void Player::insertDbQuest( uint16_t questId, uint8_t index, uint8_t seq ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::CHARA_QUEST_INS );
  stmt->setUInt64( 1, m_characterId );
  stmt->setInt( 2, index );
  stmt->setInt( 3, questId );
  stmt->setInt( 4, seq );
  stmt->setInt( 5, 0 );
  stmt->setInt( 6, 0 );
  stmt->setInt( 7, 0 );
  stmt->setInt( 8, 0 );
  stmt->setInt( 9, 0 );
  stmt->setInt( 10, 0 );
  stmt->setInt( 11, 0 );
  stmt->setInt( 12, 0 );
  db.execute( stmt );
}

void Player::insertDbQuest( const World::Quest& quest, uint8_t index ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::CHARA_QUEST_INS );
  stmt->setUInt64( 1, m_characterId );
  stmt->setInt( 2, index );
  stmt->setInt( 3, quest.getId() );
  stmt->setInt( 4, quest.getSeq() );
  stmt->setInt( 5, quest.getFlags() );
  stmt->setInt( 6, quest.getUI8A() );
  stmt->setInt( 7, quest.getUI8B() );
  stmt->setInt( 8, quest.getUI8C() );
  stmt->setInt( 9, quest.getUI8D() );
  stmt->setInt( 10, quest.getUI8E() );
  stmt->setInt( 11, quest.getUI8F() );
  stmt->setInt( 12, 0 );
  db.execute( stmt );
}

ItemPtr Player::createItem( uint32_t catalogId, uint32_t quantity, bool isHq )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto& itemMgr = Common::Service< World::Manager::ItemMgr >::ref();

  auto itemInfo = exdData.getRow< Excel::Item >( catalogId );

  if( !itemInfo )
    return nullptr;

  uint8_t flags = isHq ? 1 : 0;

  ItemPtr pItem = make_Item( itemMgr.getNextUId(), catalogId, isHq );

  pItem->setStackSize( quantity );

  // The next award may immediately query MAX(ItemId) or merge into this stack.
  db.directExecute( "INSERT INTO charaglobalitem ( CharacterId, itemId, catalogId, stack, flags ) VALUES ( " +
                     std::to_string( m_characterId ) + ", " +
                     std::to_string( pItem->getUId() ) + ", " +
                     std::to_string( pItem->getId() ) + ", " +
                     std::to_string( quantity ) + ", " +
                     std::to_string( flags ) + ");" );

  return pItem;
}

namespace
{
  // Pair misplaced items first so even two full tabs can be repaired.
  void repairAccessoryTabs( uint64_t characterId, ItemContainer& left, ItemContainer& right )
  {
    const auto misplaced = []( ItemContainer& tab, uint16_t destination ) {
      std::vector< uint16_t > slots;
      // Pop in slot order so matching pairs keep their original index.
      for( auto it = tab.getItemMap().rbegin(); it != tab.getItemMap().rend(); ++it )
      {
        const auto& [ slot, item ] = *it;
        if( item && ItemMgr::getCharaEquipSlotCategoryToArmoryId( item->getSlot() ) == destination )
          slots.push_back( slot );
      }
      return slots;
    };
    auto toRight = misplaced( left, right.getId() );
    auto toLeft = misplaced( right, left.getId() );
    if( toRight.empty() && toLeft.empty() )
      return;

    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    const auto tabs = fmt::format( "charaiteminventory a JOIN charaiteminventory b ON b.CharacterId = a.CharacterId "
                                   "AND b.storageId = {}", right.getId() );
    const auto owner = fmt::format( "a.CharacterId = {} AND a.storageId = {}", characterId, left.getId() );
    while( !toRight.empty() || !toLeft.empty() )
    {
      const int leftSlot = toRight.empty() ? left.getFreeSlot() : toRight.back();
      const int rightSlot = toLeft.empty() ? right.getFreeSlot() : toLeft.back();
      if( leftSlot < 0 || rightSlot < 0 )
        break;

      auto leftItem = left.getItem( leftSlot );
      auto rightItem = right.getItem( rightSlot );
      const auto leftId = leftItem ? leftItem->getUId() : 0;
      const auto rightId = rightItem ? rightItem->getUId() : 0;
      // Move only the references, atomically, if both saved slots still match.
      db.directExecute( fmt::format(
        "UPDATE {} SET a.container_{} = {}, b.container_{} = {} WHERE {} "
        "AND COALESCE(a.container_{}, 0) = {} AND COALESCE(b.container_{}, 0) = {}",
        tabs, leftSlot, rightId, rightSlot, leftId, owner, leftSlot, leftId, rightSlot, rightId ) );
      auto result = db.query( fmt::format(
        "SELECT 1 FROM {} WHERE {} AND a.container_{} = {} AND b.container_{} = {}",
        tabs, owner, leftSlot, rightId, rightSlot, leftId ) );
      if( !result || !result->next() )
        break;

      left.setItem( leftSlot, rightItem );
      right.setItem( rightSlot, leftItem );
      if( leftItem )
        toRight.pop_back();
      if( rightItem )
        toLeft.pop_back();
    }
  }

  // Old saves may reference the same stack in several bag slots. Move each
  // reference atomically, without changing the item record or adding its count.
  bool moveBagCrystal( uint64_t characterId, uint16_t bag, uint16_t slot, const Item& item )
  {
    auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
    const auto dest = Inventory::crystalSlot( item.getId() );
    const auto storage = static_cast< uint16_t >( Crystal );
    const auto containers = fmt::format(
      "charaiteminventory b JOIN charaiteminventory c ON c.CharacterId = b.CharacterId AND c.storageId = {}", storage );
    const auto source = fmt::format( "b.CharacterId = {} AND b.storageId = {}", characterId, bag );
    db.directExecute( fmt::format(
      "UPDATE {} JOIN charaglobalitem i ON i.CharacterId = b.CharacterId AND i.itemId = b.container_{} "
      "SET c.container_{} = {}, b.container_{} = 0 "
      "WHERE {} AND i.itemId = {} AND i.catalogId = {} AND i.deleted = 0 AND COALESCE(c.container_{}, 0) IN (0, {})",
      containers, slot, dest, item.getUId(), slot, source, item.getUId(), item.getId(), dest, item.getUId() ) );

    // A missing container or a different stack in the destination must leave
    // the bag intact. Only mirror a confirmed move into the login snapshot.
    auto result = db.query( fmt::format( "SELECT 1 FROM {} WHERE {} AND b.container_{} = 0 AND c.container_{} = {}",
                                         containers, source, slot, dest, item.getUId() ) );
    return result && result->next();
  }
}// namespace

bool Player::loadInventory()
{
  auto& itemMgr = Common::Service< World::Manager::ItemMgr >::ref();
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  //////////////////////////////////////////////////////////////////////////////////////////////////////
  // load active gearset
  auto res = db.query( "SELECT storageId, container_0, container_1, container_2, container_3, "
                         "container_4, container_5, container_6, container_7, "
                         "container_8, container_9, container_10, container_11, "
                         "container_12, container_13 "
                         "FROM charaitemgearset " \
                               "WHERE CharacterId =  " + std::to_string( m_characterId ) + " " \
                               "ORDER BY storageId ASC;" );
  if( !res )
    return false;

  while( res->next() )
  {
    uint16_t storageId = res->getUInt16( 1 );

    for( uint32_t i = 1; i <= 14; i++ )
    {
      uint64_t uItemId = res->getUInt64( i + 1 );
      if( uItemId == 0 )
        continue;

      ItemPtr pItem = itemMgr.loadItem( uItemId );

      if( pItem == nullptr )
        continue;

      m_storageMap[ storageId ]->getItemMap()[ i - 1 ] = pItem;
    }
  }

  res.reset();

  ///////////////////////////////////////////////////////////////////////////////////////////////////////
  // Load everything
  auto bagRes = db.query( "SELECT storageId, "
                            "container_0, container_1, container_2, container_3, container_4, "
                            "container_5, container_6, container_7, container_8, container_9, "
                            "container_10, container_11, container_12, container_13, container_14, "
                            "container_15, container_16, container_17, container_18, container_19, "
                            "container_20, container_21, container_22, container_23, container_24, "
                            "container_25, container_26, container_27, container_28, container_29, "
                            "container_30, container_31, container_32, container_33, container_34 "
                            "FROM charaiteminventory " \
                                  "WHERE CharacterId =  " + std::to_string( m_characterId ) + " " \
                                  "ORDER BY storageId ASC;" );
  if( !bagRes )
    return false;

  while( bagRes->next() )
  {
    uint16_t storageId = bagRes->getUInt16( 1 );
    for( uint32_t i = 1; i <= m_storageMap[ storageId ]->getMaxSize(); i++ )
    {
      uint64_t uItemId = bagRes->getUInt64( i + 1 );
      if( uItemId == 0 )
        continue;

      ItemPtr pItem = itemMgr.loadItem( uItemId );

      if( pItem == nullptr )
        continue;

      m_storageMap[ storageId ]->getItemMap()[ i - 1 ] = pItem;
    }
  }

  bagRes.reset();

  repairAccessoryTabs( m_characterId, *m_storageMap[ ArmoryEar ], *m_storageMap[ ArmoryNeck ] );
  // Only repair misplaced armoury items. Bags and both equipped ring slots
  // are valid locations even when the ring tab has room.
  for( const auto& [ storage, tab ] : m_storageMap )
  {
    if( storage != ArmoryRing && ItemMgr::isArmory( storage ) )
      repairAccessoryTabs( m_characterId, *tab, *m_storageMap[ ArmoryRing ] );
  }

  auto& crystals = m_storageMap[ Crystal ];
  for( const auto bag : { Bag0, Bag1, Bag2, Bag3 } )
  {
    auto& container = m_storageMap[ bag ];
    for( uint16_t slot = 0; slot < container->getMaxSize(); ++slot )
    {
      auto pItem = container->getItem( slot );
      if( !pItem || !Inventory::isCrystal( pItem->getId() ) )
        continue;

      const auto dest = Inventory::crystalSlot( pItem->getId() );
      auto pExisting = crystals->getItem( dest );
      if( pExisting && pExisting->getUId() != pItem->getUId() )
        continue;
      if( !moveBagCrystal( m_characterId, bag, slot, *pItem ) )
        continue;

      crystals->setItem( dest, pItem );
      container->removeItem( slot, false );
    }
  }

  auto currencyRes = db.query(fmt::format("SELECT storageId, "
    "container_0, container_1, container_2, container_3, container_4, "
    "container_5, container_6, container_7, container_8, container_9, "
    "container_10, container_11 "
    "FROM charaitemcurrency " \
    "WHERE CharacterId = {0} " \
    "ORDER BY storageId ASC;", std::to_string(m_characterId)));
  if( !currencyRes )
    return false;

  while ( currencyRes->next() )
  {
    uint16_t storageId = currencyRes->getUInt16( 1 );
    for( uint32_t i = 1; i <= m_storageMap[ storageId ]->getMaxSize(); i++ )
    {
      uint32_t money = currencyRes->getUInt( i + 1 );
      auto slot = i - 1;
      auto currItem = m_storageMap[ Currency ]->getItem( slot );

      // A paid ticket can survive logout with exactly zero MGP left.
      if( money == 0 && !( Common::isOfflineSession() && static_cast< Common::CurrencyType >( i ) == Common::CurrencyType::Mgp ) )
        continue;

      if( !currItem )
      {
        currItem = createItem( currencyTypeToItem( static_cast< Common::CurrencyType >( i ) ) );
        m_storageMap[ Currency ]->setItem( slot, currItem );
      }

      m_storageMap[ Currency ]->getItem( slot )->setStackSize( money );
    }
  }

  return true;
}

bool Player::loadFriendList()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_FRIENDLIST_SEL );
  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );

  if( !res || !res->next() )
  {
    Logger::error( "Failed to load friendlist data for character#{}", m_characterId );
    return false;
  }

  auto friendList = res->getBlobVector( "CharacterIdList" );
  auto friendInviteList = res->getBlobVector( "InviteDataList" );

  if( !friendList.empty() )
    std::memcpy( m_friendList.data(), friendList.data(), friendList.size() );

  if( !friendInviteList.empty() )
    std::memcpy( m_friendInviteList.data(), friendInviteList.data(), friendInviteList.size() );

  return true;
}

bool Player::loadBlacklist()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto stmt = db.getPreparedStatement( Db::ZoneDbStatements::CHARA_BLACKLIST_SEL );
  stmt->setUInt64( 1, m_characterId );
  auto res = db.query( stmt );

  if( !res || !res->next() )
  {
    Logger::error( "Failed to load blacklist data for character#{}", m_characterId );
    return false;
  }

  auto blacklist = res->getBlobVector( "CharacterIdList" );

  if( !blacklist.empty() )
    std::memcpy( m_blacklist.data(), blacklist.data(), blacklist.size() );

  return true;
}


bool Player::syncLastDBWrite()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto res = db.query( "SELECT UNIX_TIMESTAMP(UPDATE_DATE) FROM charainfo WHERE characterid = " + std::to_string( m_characterId ) );

  if( !res || !res->next() )
  {
    Logger::error( "Failed to load update date for character#{}", m_characterId );
    return false;
  }

  auto lastWrite = res->getUInt64( 1 );

  m_lastDBWrite = lastWrite;

  return true;
}
