#include <Database/CharacterFlags.h>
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
  auto res = db.queryOne( Db::CHARA_SEL, characterId );
  if( !res )
    return false;

  m_id = res->get< uint32_t >( "EntityId" );

  auto name = res->get< std::string >( "Name" );
  std::strncpy( m_name, name.c_str(), sizeof( m_name ) - 1 );
  m_name[ sizeof( m_name ) - 1 ] = '\0';

  auto zoneId = res->get< uint32_t >( "TerritoryType" );
  m_territoryId = res->get< uint32_t >( "TerritoryId" );
  m_prevTerritoryTypeId = res->get< uint32_t >( "OTerritoryType" );
  m_prevTerritoryId = res->get< uint32_t >( "OTerritoryId" );

  // Position
  m_pos.x = res->get< float >( "PosX" );
  m_pos.y = res->get< float >( "PosY" );
  m_pos.z = res->get< float >( "PosZ" );
  setRot( res->get< float >( "PosR" ) );

  m_prevPos.x = res->get< float >( "OPosX" );
  m_prevPos.y = res->get< float >( "OPosY" );
  m_prevPos.z = res->get< float >( "OPosZ" );
  m_prevRot = res->get< float >( "OPosR" );

  m_territoryTypeId = zoneId;

  // Model
  res->readBlob( "Customize", m_customize );

  // Minimal info

  m_guardianDeity = res->get< uint8_t >( "GuardianDeity" );
  m_birthDay = res->get< uint8_t >( "BirthDay" );
  m_birthMonth = res->get< uint8_t >( "BirthMonth" );
  m_status = static_cast< ActorStatus >( res->get< uint32_t >( "Status" ) );
  m_emoteMode = res->get< uint32_t >( "EmoteModeType" );

  m_activeTitle = res->get< uint16_t >( "ActiveTitle" );

  m_class = static_cast< ClassJob >( res->get< uint32_t >( "Class" ) );
  m_homePoint = res->get< uint8_t >( "Homepoint" );
  m_firstClass = static_cast< ClassJob >( res->get< uint32_t >( "FirstClass" ) );

  // Additional data
  m_voice = res->get< uint8_t >( "Voice" );
  m_startTown = res->get< uint8_t >( "StartTown" );
  m_playTime = res->get< uint32_t >( "TotalPlayTime" );
  m_restedExp.restore( res->get< uint32_t >( "RestPoint" ), 0, 0, false );

  m_bNewGame = res->get< bool >( "IsNewGame" );
  m_bNewAdventurer = res->get< bool >( "IsNewAdventurer" );
  m_openingSequence = res->get< uint8_t >( "OpeningSequence" );

  // check if opening sequence should be skipped
  auto& server = Common::Service< World::WorldServer >::ref();
  auto skipOpening = server.getConfig().skipOpening;
  if( m_openingSequence < 2 && skipOpening )
    m_openingSequence = 2;

  m_gc = res->get< uint8_t >( "GrandCompany" );
  m_cfPenaltyUntil = res->get< uint32_t >( "CFPenaltyUntil" );
  m_activeTitle = res->get< uint16_t >( "ActiveTitle" );

  m_gmRank = res->get< uint8_t >( "GMRank" );

  m_equippedMannequin = res->get< uint8_t >( "EquippedMannequin" );

  m_configFlags = res->get< uint8_t >( "EquipDisplayFlags" );

  m_pose = res->get< uint8_t >( "Pose" );

  // Blobs

  Db::readCharacterFlags( *res, "HowTo", m_howTo, 33 );
  Db::readCharacterFlags( *res, "QuestCompleteFlags", m_questCompleteFlags, 476 );
  Db::readCharacterFlags( *res, "Aetheryte", m_aetheryte, 17 );
  const auto questTracking = res->blob( "QuestTracking" );

  m_buddyName = res->get< std::string >( "BuddyName" );
  const auto buddyByte = [&]( std::string_view field ) { return res->get< uint8_t >( field ); };
  m_battleBuddy.restore( { res->get< uint32_t >( "BuddyExp" ), buddyByte( "BuddyRank" ), buddyByte( "BuddyCap" ),
                            { buddyByte( "BuddyDefender" ), buddyByte( "BuddyAttacker" ), buddyByte( "BuddyHealer" ) } } );
  const auto stands = res->blob( "ChocoboTaxiStands" );
  if( stands.size() == m_chocoboTaxiStands.size() )
    std::copy( stands.begin(), stands.end(), m_chocoboTaxiStands.begin() );

  const auto dutyUnlocks = res->blob( "DutyUnlocks" );
  const auto entries = res->blob( "LeveJournal" );
  const auto history = res->blob( "LeveHistory" );
  m_leveJournal.load( { entries.begin(), entries.end() }, { history.begin(), history.end() },
                      res->get< uint32_t >( "LeveRefresh" ), res->get< uint32_t >( "LeveAllowances" ) );
  const auto dutyClears = res->blob( "DutyClears" );
  m_dutyProgress.load( { dutyUnlocks.begin(), dutyUnlocks.end() }, { dutyClears.begin(), dutyClears.end() } );

  const auto unlocks = res->blob( "Unlocks" );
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

  Db::readCharacterFlags( *res, "Discovery", m_discovery, 421 );
  Db::readCharacterFlags( *res, "Minions", m_minionGuide, 40 );
  Db::readCharacterFlags( *res, "Mounts", m_mountGuide, 17 );
  res->readBlob( "TitleList", m_titleList );
  res->readBlob( "Orchestrion", m_orchestrion );
  res->readBlob( "GrandCompanyRank", m_gcRank );

  // Stats
  m_hp = res->get< uint32_t >( "Hp" );
  m_mp = res->get< uint32_t >( "Mp" );
  m_tp = res->get< uint32_t >( "Tp" );
  m_mount = res->get< uint8_t >( "Mount" );
  const World::Action::ItemAction::SavedMeal meal{ res->get< uint16_t >( "MealParam" ), res->get< uint32_t >( "MealRemainingMs" ) };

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
  auto result = db.queryOne( fmt::format( "SELECT * FROM charatribaljournal WHERE CharacterId = {}", m_characterId ) );
  if( result )
  {
    auto& journal = m_tribalJournal;
    journal.reputation = { static_cast< uint16_t >( result->get< uint32_t >( "Amaljaa" ) ), static_cast< uint16_t >( result->get< uint32_t >( "Sylph" ) ),
                           static_cast< uint16_t >( result->get< uint32_t >( "Kobold" ) ), static_cast< uint16_t >( result->get< uint32_t >( "Sahagin" ) ),
                           static_cast< uint16_t >( result->get< uint32_t >( "Ixal" ) ) };
    journal.day = result->get< uint32_t >( "ResetDay" );
    journal.morbidTurnInDay = result->get< uint32_t >( "MorbidTurnInDay" );
    std::istringstream input( result->get< std::string >( "Accepted" ) );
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
  db.execute( fmt::format(
    "REPLACE INTO charatribaljournal (CharacterId, ResetDay, Accepted, Amaljaa, Sylph, Kobold, Sahagin, Ixal, MorbidTurnInDay) "
    "VALUES ({}, {}, '{}', {}, {}, {}, {}, {}, {})", m_characterId, m_tribalJournal.day,
    ids.str(), rep[ 0 ], rep[ 1 ], rep[ 2 ], rep[ 3 ], rep[ 4 ], m_tribalJournal.morbidTurnInDay ) );
}

bool Player::loadActiveQuests()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto rows = db.query( Db::CHARA_SEL_QUEST, m_characterId );

  m_questNotices = {};
  for( size_t idx = 0; idx < 30; ++ idx )
    m_quests[ idx ] = World::Quest();

  for( auto res : rows )
  {
    auto slotId = res.get< uint8_t >( 2 );
    if( slotId >= m_quests.size() )
      continue;

    auto quest = World::Quest( res.get< uint16_t >( 3 ), res.get< uint8_t >( 4 ), res.get< uint8_t >( 5 ) );
    quest.setUI8A( res.get< uint8_t >( 6 ) );
    quest.setUI8B( res.get< uint8_t >( 7 ) );
    quest.setUI8C( res.get< uint8_t >( 8 ) );
    quest.setUI8D( res.get< uint8_t >( 9 ) );
    quest.setUI8E( res.get< uint8_t >( 10 ) );
    quest.setUI8F( res.get< uint8_t >( 11 ) );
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
  for( auto row : db.query( Db::ZoneDbStatements::CHARA_ACHIEV_SEL, m_characterId ) )
  {
    // progress data is a packed list of ( key, value ) uint32 pairs
    auto progressData = row.blob( "ProgressData" );
    std::unordered_map< uint32_t, uint32_t > progressMap;
    for( size_t offset = 0; offset + 2 * sizeof( uint32_t ) <= progressData.size(); offset += 2 * sizeof( uint32_t ) )
    {
      uint32_t key, val;
      std::memcpy( &key, progressData.data() + offset, sizeof( key ) );
      std::memcpy( &val, progressData.data() + offset + sizeof( key ), sizeof( val ) );
      progressMap[ key ] = val;
    }

    row.readBlob( "UnlockList", m_achievementData.unlockList );
    m_achievementData.progressData = std::move( progressMap );

    // characters created by older versions were given a 20 byte all-zero history blob
    // while the history is 10 bytes; an empty history in either form is valid
    constexpr size_t legacyHistorySize = 20;
    auto history = row.blob( "HistoryList" );
    if( history.size() == legacyHistorySize && std::all_of( history.begin(), history.end(), []( uint8_t b ) { return b == 0; } ) )
      m_achievementData.history.fill( 0 );
    else
      row.readBlob( "HistoryList", m_achievementData.history );
  }

  return true;
}

bool Player::loadClassData()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  // ClassIdx, Exp, Lvl, BorrowAction, PhysicalBonus
  auto rows = db.query( Db::CHARA_CLASS_SEL, m_characterId );

  for( auto res : rows )
  {
    auto index = res.get< uint16_t >( 1 );
    if( index >= m_classArray.size() || index >= m_expArray.size() || index >= m_borrowActions.size() )
      continue;

    auto exp = res.get< uint32_t >( 2 );
    auto lvl = res.get< uint8_t >( 3 );
    auto borrowAction = res.blob( "BorrowAction" );
    auto points = res.blob( "PhysicalBonus" );
    auto& bonus = m_physicalBonuses[ index ];
    bonus.fill( 0 );
    if( points.size() == bonus.size() )
      std::copy( points.begin(), points.end(), bonus.begin() );

    m_classArray[ index ] = lvl;
    m_expArray[ index ] = exp;
    auto& actions = m_borrowActions[ index ];
    actions.fill( 0 );
    if( borrowAction.size() != 0 )
      std::memcpy( actions.data(), borrowAction.data(), std::min( borrowAction.size(), sizeof( actions ) ) );
  }

  return true;
}

bool Player::loadSearchInfo()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( Db::ZoneDbStatements::CHARA_SEL_SEARCHINFO, m_characterId );

  if( !row )
  {
    Logger::error( "Failed to load search info for character#{}", m_characterId );
    return false;
  }

  m_searchSelectClass = row->get< uint8_t >( 2 );
  m_searchSelectRegion = row->get< uint8_t >( 3 );

  // todo: internally use an std::string instead of a char[]
  auto searchMessage = row->text( 4 );
  std::memset( m_searchMessage, 0, sizeof( m_searchMessage ) );
  std::copy_n( searchMessage.data(), std::min( searchMessage.size(), sizeof( m_searchMessage ) - 1 ), m_searchMessage );

  return true;
}


bool Player::loadHuntingLog()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( Db::ZoneDbStatements::CHARA_MONSTERNOTE_SEL, m_characterId );

  if( !row )
  {
    Logger::error( "Failed to load hunting log data for character#{}", m_characterId );
    return false;
  }

  // each category is the rank byte followed by the entries
  for( auto i = 0; i < 12; ++i )
  {
    auto cat = row->blob( fmt::format( "Category_{}", i ) );
    auto& entry = m_huntingLogEntries[ i ];
    static_assert( sizeof( entry ) == 41 );
    if( cat.size() > sizeof( entry ) )
      throw Mysql::Error( "Oversized hunting log category" );
    entry = {};
    std::memcpy( &entry, cat.data(), cat.size() );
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

  const auto& unlocks = m_dutyProgress.unlocks();
  const auto& clears = m_dutyProgress.clears();
  const auto& buddy = m_battleBuddy.progress();
  const auto meal = World::Action::ItemAction::saveMeal( *this );
  std::vector< uint8_t > customVec( sizeof( m_customize ) );
  std::memcpy( customVec.data(), m_customize, sizeof( m_customize ) );

  std::vector< uint8_t > modelVec( sizeof( m_modelEquip ) );
  std::memcpy( modelVec.data(), m_modelEquip, sizeof( m_modelEquip ) );

  std::vector< uint8_t > titleListVec( sizeof( m_titleList ) );
  std::memcpy( titleListVec.data(), m_titleList.data(), m_titleList.size() );

  std::vector< uint8_t > aetheryteVec( m_aetheryte.size() );
  std::memcpy( aetheryteVec.data(), m_aetheryte.data(), m_aetheryte.size() );

  std::vector< uint8_t > howToVec( sizeof( m_howTo ) );
  std::memcpy( howToVec.data(), m_howTo.data(), m_howTo.size() );

  std::vector< uint8_t > minionsVec( sizeof( m_minionGuide ) );
  std::memcpy( minionsVec.data(), m_minionGuide.data(), m_minionGuide.size() );

  std::vector< uint8_t > mountsVec( sizeof( m_mountGuide ) );
  std::memcpy( mountsVec.data(), m_mountGuide.data(), m_mountGuide.size() );

  std::vector< uint8_t > orchestrionVec( m_orchestrion.size() );
  std::memcpy( orchestrionVec.data(), m_orchestrion.data(), m_orchestrion.size() );

  std::vector< uint8_t > questCompleteVec( m_questCompleteFlags.size() );
  std::memcpy( questCompleteVec.data(), m_questCompleteFlags.data(), m_questCompleteFlags.size() );

  auto questTrackerVec = m_questTracking.save();

  std::vector< uint8_t > discoveryVec( m_discovery.size() );
  std::memcpy( discoveryVec.data(), m_discovery.data(), m_discovery.size() );

  std::vector< uint8_t > unlockVec( m_unlocks.size() );
  std::memcpy( unlockVec.data(), m_unlocks.data(), m_unlocks.size() );

  db.asyncExecute( Db::CHARA_UP,
              getHp(), // 1
              getMp(), // 2
              getTp(), // 3 TP
              0, // 4 GP
              0, // 5 Mode
              m_mount, // 6 Mount
              0, // 7 InvicibleGM
              m_voice, // 8
              std::move( customVec ), // 9 Customize
              m_modelMainWeapon, // 10
              m_modelSubWeapon, // 11
              m_modelSystemWeapon, // 12
              std::move( modelVec ), // 13 ModelEquip
              m_emoteMode, // 14 EmodeModeType
              0, // 15 Language
              m_bNewGame, // 16
              m_bNewAdventurer, // 17
              m_territoryTypeId, // 18 TerritoryType
              m_territoryId, // 19 TerritoryId
              m_pos.x, // 20
              m_pos.y, // 21
              m_pos.z, // 22
              getRot(), // 23
              m_prevTerritoryTypeId, // 24 OTerritoryType
              m_prevTerritoryId, // 25 OTerritoryId
              m_prevPos.x, // 26
              m_prevPos.y, // 27
              m_prevPos.z, // 28
              m_prevRot, // 29
              static_cast< uint8_t >( getClass() ), // 30
              static_cast< uint8_t >( getStatus() ), // 31
              m_playTime, // 32
              m_homePoint, // 33
              std::vector< uint8_t >{ 0, 0, 0 }, // 34 FavoritePoint
              getRestPoint(), // 35 RestPoint
              m_activeTitle, // 36 ActiveTitle
              std::move( titleListVec ), // 37
              std::move( aetheryteVec ), // 38
              std::move( howToVec ), // 39
              std::move( minionsVec ), // 40
              std::move( mountsVec ), // 41
              std::move( orchestrionVec ), // 42
              m_equippedMannequin, // 43 EquippedMannequin
              0, // 44 DisplayFlags
              std::move( questCompleteVec ), // 45
              m_openingSequence, // 46
              std::move( questTrackerVec ), // 47
              m_gc, // 48
              std::vector< uint8_t >{ m_gcRank[ 0 ], m_gcRank[ 1 ], m_gcRank[ 2 ] }, // 49 GrandCompanyRank
              std::move( discoveryVec ), // 50
              m_gmRank, // 51
              m_configFlags, // 52
              std::move( unlockVec ), // 53
              m_cfPenaltyUntil, // 54
              m_pose, // 55
              std::vector< uint8_t >( unlocks.begin(), unlocks.end() ), // 56
              std::vector< uint8_t >( clears.begin(), clears.end() ), // 57
              std::vector< uint8_t >( m_chocoboTaxiStands.begin(), m_chocoboTaxiStands.end() ), // 58
              m_leveJournal.saveSlots(), // 59
              std::vector< uint8_t >( m_leveJournal.completed.begin(), m_leveJournal.completed.end() ), // 60
              m_leveJournal.lastRefresh, m_leveJournal.allowances, // 61-62
              m_buddyName, buddy.exp, buddy.rank, buddy.cap, // 63-66
              buddy.skills[ 0 ], buddy.skills[ 1 ], buddy.skills[ 2 ], // 67-69
              meal.param, meal.remainingMs, m_characterId ); // 70-72
}

void Player::updateDbClass() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint8_t classJobIndex = exdData.getRow< Excel::ClassJob >( static_cast<uint8_t>( getClass() ) )->data().WorkIndex;
  auto& borrowAction = m_borrowActions[ classJobIndex ];

  const auto& bonus = m_physicalBonuses[ classJobIndex ];
  std::vector< uint8_t > borrowActionVec( sizeof( borrowAction ) );
  std::memcpy( borrowActionVec.data(), borrowAction.data(), borrowActionVec.size() );
  db.asyncExecute( Db::CHARA_CLASS_UP, getCurrentExp(), getLevel(), std::move( borrowActionVec ),
                   std::vector< uint8_t >( bonus.begin(), bonus.end() ), m_characterId, classJobIndex );
}

void Player::updateDbMonsterNote()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  // Category_0-11
  std::array< std::vector< uint8_t >, Common::ARRSIZE_MONSTERNOTE > categories;
  for( size_t i = 0; i < categories.size(); ++i )
  {
    auto& vector = categories[ i ];
    vector.resize( 41 );
    vector[ 0 ] = m_huntingLogEntries[ i ].rank;

    std::memcpy( &vector[ 1 ], reinterpret_cast< uint8_t* >( m_huntingLogEntries[ i ].entries ), 40 );
  }

  db.asyncExecute( Db::CHARA_MONSTERNOTE_UP,
              std::move( categories[ 0 ] ), // Category_0
              std::move( categories[ 1 ] ),
              std::move( categories[ 2 ] ),
              std::move( categories[ 3 ] ),
              std::move( categories[ 4 ] ),
              std::move( categories[ 5 ] ),
              std::move( categories[ 6 ] ),
              std::move( categories[ 7 ] ),
              std::move( categories[ 8 ] ),
              std::move( categories[ 9 ] ),
              std::move( categories[ 10 ] ),
              std::move( categories[ 11 ] ), // Category_11
              m_characterId );
}

void Player::updateDbFriendList()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  std::vector< uint8_t > friendIds( 1600 );
  std::vector< uint8_t > inviteIds( 1600 );

  std::memcpy( friendIds.data(), m_friendList.data(), 1600 );
  std::memcpy( inviteIds.data(), m_friendInviteList.data(), 1600 );

  db.asyncExecute( Db::CHARA_FRIENDLIST_UP, std::move( friendIds ), std::move( inviteIds ), m_characterId );
}


void Player::updateDbBlacklist()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

  std::vector< uint8_t > blIds( 1600 );

  std::memcpy( blIds.data(), m_blacklist.data(), 1600 );

  db.asyncExecute( Db::CHARA_BLACKLIST_UP, std::move( blIds ), m_characterId );
}

void Player::updateDbAchievement()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();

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

  db.asyncExecute( Db::CHARA_ACHIEV_UP, std::move( unlockList ), std::move( progressList ), std::move( history ), m_characterId );
}


void Player::insertDbClass( const uint8_t classJobIndex, uint8_t level ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  const auto& borrowAction = m_borrowActions[ classJobIndex ];
  std::vector< uint8_t > borrowActionVec( sizeof( borrowAction ) );
  std::memcpy( borrowActionVec.data(), borrowAction.data(), borrowActionVec.size() );
  db.execute( Db::CHARA_CLASS_INS, m_characterId, classJobIndex, 0, level, borrowActionVec );
}

void Player::updateDbSearchInfo() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  db.asyncExecute( Db::CHARA_SEARCHINFO_UP_SELECTCLASS, m_searchSelectClass, m_characterId );

  db.asyncExecute( Db::CHARA_SEARCHINFO_UP_SELECTREGION, m_searchSelectRegion, m_characterId );

  db.asyncExecute( Db::CHARA_SEARCHINFO_UP_SEARCHCOMMENT, std::string( m_searchMessage ), m_characterId );
}

void Player::updateDbAllQuests() const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  for( int32_t i = 0; i < 30; i++ )
  {
    if( m_quests[ i ].getId() == 0 )
      continue;

    db.asyncExecute( Db::CHARA_QUEST_UP,
                m_quests[ i ].getSeq(),
                m_quests[ i ].getFlags(),
                m_quests[ i ].getUI8A(),
                m_quests[ i ].getUI8B(),
                m_quests[ i ].getUI8C(),
                m_quests[ i ].getUI8D(),
                m_quests[ i ].getUI8E(),
                m_quests[ i ].getUI8F(),
                // todo: do we remove this col from the db? was padding but now unused in 2.x
                0,
                m_characterId,
                m_quests[ i ].getId() );
  }
}

void Player::deleteDbQuest( uint16_t questId ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  db.execute( Db::CHARA_QUEST_DEL, m_characterId, questId );
}

void Player::insertDbQuest( uint16_t questId, uint8_t index, uint8_t seq ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  db.execute( Db::CHARA_QUEST_INS, m_characterId, index, questId, seq, 0, 0, 0, 0, 0, 0, 0, 0 );
}

void Player::insertDbQuest( const World::Quest& quest, uint8_t index ) const
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  db.execute( Db::CHARA_QUEST_INS,
              m_characterId,
              index,
              quest.getId(),
              quest.getSeq(),
              quest.getFlags(),
              quest.getUI8A(),
              quest.getUI8B(),
              quest.getUI8C(),
              quest.getUI8D(),
              quest.getUI8E(),
              quest.getUI8F(),
              0 );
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
  db.execute( "INSERT INTO charaglobalitem ( CharacterId, itemId, catalogId, stack, flags ) VALUES ( " +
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
      db.execute( fmt::format(
        "UPDATE {} SET a.container_{} = {}, b.container_{} = {} WHERE {} "
        "AND COALESCE(a.container_{}, 0) = {} AND COALESCE(b.container_{}, 0) = {}",
        tabs, leftSlot, rightId, rightSlot, leftId, owner, leftSlot, leftId, rightSlot, rightId ) );
      auto result = db.queryOne( fmt::format(
        "SELECT 1 FROM {} WHERE {} AND a.container_{} = {} AND b.container_{} = {}",
        tabs, owner, leftSlot, rightId, rightSlot, leftId ) );
      if( !result )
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
    db.execute( fmt::format(
      "UPDATE {} JOIN charaglobalitem i ON i.CharacterId = b.CharacterId AND i.itemId = b.container_{} "
      "SET c.container_{} = {}, b.container_{} = 0 "
      "WHERE {} AND i.itemId = {} AND i.catalogId = {} AND i.deleted = 0 AND COALESCE(c.container_{}, 0) IN (0, {})",
      containers, slot, dest, item.getUId(), slot, source, item.getUId(), item.getId(), dest, item.getUId() ) );

    // A missing container or a different stack in the destination must leave
    // the bag intact. Only mirror a confirmed move into the login snapshot.
    auto result = db.queryOne( fmt::format( "SELECT 1 FROM {} WHERE {} AND b.container_{} = 0 AND c.container_{} = {}",
                                         containers, source, slot, dest, item.getUId() ) );
    return result.has_value();
  }
}// namespace

bool Player::loadInventory()
{
  auto& itemMgr = Common::Service< World::Manager::ItemMgr >::ref();
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  //////////////////////////////////////////////////////////////////////////////////////////////////////
  // load active gearset
  auto resRows = db.query( "SELECT storageId, container_0, container_1, container_2, container_3, "
                         "container_4, container_5, container_6, container_7, "
                         "container_8, container_9, container_10, container_11, "
                         "container_12, container_13 "
                         "FROM charaitemgearset " \
                               "WHERE CharacterId =  " + std::to_string( m_characterId ) + " " \
                               "ORDER BY storageId ASC;" );
  for( auto res : resRows )
  {
    uint16_t storageId = res.get< uint16_t >( 1 );

    for( uint32_t i = 1; i <= 14; i++ )
    {
      uint64_t uItemId = res.get< uint64_t >( i + 1 );
      if( uItemId == 0 )
        continue;

      ItemPtr pItem = itemMgr.loadItem( uItemId );

      if( pItem == nullptr )
        continue;

      m_storageMap[ storageId ]->getItemMap()[ i - 1 ] = pItem;
    }
  }


  ///////////////////////////////////////////////////////////////////////////////////////////////////////
  // Load everything
  auto bagResRows = db.query( "SELECT storageId, "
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
  for( auto bagRes : bagResRows )
  {
    uint16_t storageId = bagRes.get< uint16_t >( 1 );
    for( uint32_t i = 1; i <= m_storageMap[ storageId ]->getMaxSize(); i++ )
    {
      uint64_t uItemId = bagRes.get< uint64_t >( i + 1 );
      if( uItemId == 0 )
        continue;

      ItemPtr pItem = itemMgr.loadItem( uItemId );

      if( pItem == nullptr )
        continue;

      m_storageMap[ storageId ]->getItemMap()[ i - 1 ] = pItem;
    }
  }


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

  auto currencyResRows = db.query(fmt::format("SELECT storageId, "
    "container_0, container_1, container_2, container_3, container_4, "
    "container_5, container_6, container_7, container_8, container_9, "
    "container_10, container_11 "
    "FROM charaitemcurrency " \
    "WHERE CharacterId = {0} " \
    "ORDER BY storageId ASC;", std::to_string(m_characterId)));
  for( auto currencyRes : currencyResRows )
  {
    uint16_t storageId = currencyRes.get< uint16_t >( 1 );
    for( uint32_t i = 1; i <= m_storageMap[ storageId ]->getMaxSize(); i++ )
    {
      uint32_t money = currencyRes.get< uint32_t >( i + 1 );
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
  auto row = db.queryOne( Db::ZoneDbStatements::CHARA_FRIENDLIST_SEL, m_characterId );

  if( !row )
  {
    Logger::error( "Failed to load friendlist data for character#{}", m_characterId );
    return false;
  }

  row->readBlob( "CharacterIdList", m_friendList );
  row->readBlob( "InviteDataList", m_friendInviteList );

  return true;
}

bool Player::loadBlacklist()
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( Db::ZoneDbStatements::CHARA_BLACKLIST_SEL, m_characterId );

  if( !row )
  {
    Logger::error( "Failed to load blacklist data for character#{}", m_characterId );
    return false;
  }

  row->readBlob( "CharacterIdList", m_blacklist );

  return true;
}


bool Player::syncLastDBWrite() try
{
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto row = db.queryOne( "SELECT UNIX_TIMESTAMP(UPDATE_DATE) FROM charainfo WHERE characterid = " + std::to_string( m_characterId ) );

  if( !row )
  {
    Logger::error( "Failed to load update date for character#{}", m_characterId );
    return false;
  }

  m_lastDBWrite = row->get< uint64_t >( 1 );

  return true;
}
catch( const Mysql::Error& error )
{
  Logger::error( "Failed to read last write for character {}: {}", m_characterId, error.what() );
  return false;
}
