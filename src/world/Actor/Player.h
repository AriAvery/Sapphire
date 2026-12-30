#pragma once

#include "ForwardsZone.h"

#include <Common.h>
#include <Util/SpawnIndexAllocator.h>
#include <spdlog/fmt/fmt.h>
#include <optional>
#include <functional>

#include "Chara.h"
#include "BattleBuddy.h"
#include "SummonedPet.h"
#include "ContentFinder/DutyProgress.h"
#include "Quest/AetherCurrents.h"
#include "Quest/Quest.h"
#include "Quest/QuestNotices.h"
#include "Quest/LeveJournal.h"
#include "RestedExp.h"
#include "ExpChain.h"
#include "Quest/QuestTracker.h"
#include "Quest/TribalJournal.h"
#include "Event/EventHandler.h"

#include <map>
#include <queue>
#include <array>

namespace Sapphire::World
{
  class OfflineParty;
  class OfflinePartyTest;
  namespace Spiritbond { enum class Activity; }
}

namespace Sapphire::Db { class Transaction; }
namespace Sapphire::Entity { struct PlayerChange; }

namespace Sapphire::Entity
{

  /** Class representing the Player
  *  Inheriting from Actor
  *
  */
  class Player : public Chara
  {
    friend class Sapphire::World::OfflineParty;
    friend class Sapphire::World::OfflinePartyTest;

  public:
    using TitleList = std::array< uint8_t, Common::ARRSIZE_TITLELIST >;
    using HowToList = std::array< uint8_t, Common::ARRSIZE_HOWTO >;
    using MinionList = std::array< uint8_t, Common::ARRSIZE_MINIONS >;
    using MountList = std::array< uint8_t, Common::ARRSIZE_MOUNTS >;
    using QuestComplete = std::array< uint8_t, Common::ARRSIZE_QUESTCOMPLETE >;
    using Discovery = std::array< uint8_t, Common::ARRSIZE_DISCOVERY >;
    using AetheryteList = std::array< uint8_t, Common::ARRSIZE_AETHERYTES >;
    using TripleTriadCards = std::array< uint8_t, 20 >;
    using ChocoboTaxiStandList = std::array< uint8_t, 8 >;
    using UnlockList = std::array< uint8_t, Common::ARRSIZE_UNLOCKS >;
    using OrchestrionList = std::array< uint8_t, Common::ARRSIZE_ORCHESTRION >;
    using Condition = std::array< uint8_t, Common::ARRSIZE_CONDITION >;

    using ClassList = std::array< uint16_t, Common::ARRSIZE_CLASSJOB >;
    using ExpList = std::array< uint32_t, Common::ARRSIZE_CLASSJOB >;
    using BorrowAction = std::array< uint32_t, Common::ARRSIZE_BORROWACTION >;
    using PhysicalBonus = std::array< uint8_t, 6 >;
    using PosePreferences = std::array< uint8_t, 5 >;

    struct AchievementData {
      std::array< uint8_t, 2048 / 8 > unlockList;
      std::unordered_map< uint32_t, uint32_t > progressData;
      std::array< uint16_t, 5 > history;
    };

    /*! Contructor */
    Player();

    /*! Destructor */
    ~Player();

    void autoAttack( CharaPtr pTarget ) override;

    // EventHandlers
    //////////////////////////////////////////////////////////////////////////////////////////////////////

    /*! add an event to the event array */
    void addEvent( Event::EventHandlerPtr pEvent );

    /*! retrieve an event from the event array */
    Event::EventHandlerPtr getEvent( uint32_t eventId ) const;

    /*! get number of active events */
    size_t getEventCount();

    /*! remove an event from the event array */
    void removeEvent( uint32_t eventId );

    /*! return the eventlist */
    std::map< uint32_t, Event::EventHandlerPtr >& getEventListRef();

    // Events
    //////////////////////////////////////////////////////////////////////////////////////////////////////

    /*! Event to be called on update tick */
    void onTick() override;

    /*! Event to be called upon player death */
    void onDeath() override;

    // Quest
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! load data for currently active quests */
    bool loadActiveQuests();

    /*! update quest ( register it as active quest if new ) */
    void updateQuest( const World::Quest& quest );

    /*! return true if quest is currently active */
    bool hasQuest( uint32_t questId );

    std::optional< World::Quest > getQuest( uint32_t questId );

    /*! return the index of a given quest in the players quest list */
    int8_t getQuestIndex( uint16_t questId );
    World::Quest& getQuestByIndex( uint16_t questId );
    World::QuestNotices& getQuestNotices( uint8_t slot ) { return m_questNotices.at( slot ); }

    int16_t getQuestTracking( uint8_t index ) const;

    uint16_t getQuestItemIcon( uint32_t itemId );

    /*! finish a given quest */
    void finishQuest( uint16_t questId, uint32_t optionalChoice = 0 );

    /*! finish a given quest */
    void unfinishQuest( uint16_t questId );

    /*! remove a given quest */
    void removeQuest( uint16_t questId, bool completing = false );

    bool isQuestCompleted( uint32_t questId );
    uint8_t tribalRank( uint8_t tribe );
    const World::TribalJournal& tribalJournal() const { return m_tribalJournal; }

    /*! add a quest to the completed quests mask */
    void updateQuestsCompleted( uint32_t questId );

    /*! remove a quest from the completed quest mask */
    void removeQuestsCompleted( uint32_t questId );

    /*! get the curent opening sequence */
    uint8_t getOpeningSequence() const;

    /*! set te current opening sequence */
    void setOpeningSequence( uint8_t seq );

    std::array< World::Quest, 30 >& getQuestArrayRef();

    QuestComplete& getQuestCompleteFlags();

    // Inventory / Item / Currency / Shop
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! equip an item to a specified slot */
    void equipItem( Common::GearSetSlot equipSlotId, Item& item, bool sendModel );

    /*! remove an item from an equipment slot */
    void unequipItem( Common::GearSetSlot equipSlotId, Item& item, bool sendModel );

    /*! equip a weapon, possibly forcing a job change */
    void equipWeapon( const Item& item );

    /*! equip a soul crystal, possibly forcing a job change*/
    void equipSoulCrystal( const Item& item );

    /*! unequip a soul crystal, returning to the base class*/
    void unequipSoulCrystal();

    /*! get player ilvl */
    uint16_t getItemLevel() const;

    /*! get the current main hand model */
    uint64_t getModelMainWeapon() const;

    /*! get the current off hand model */
    uint64_t getModelSubWeapon() const;

    /*! get the current system hand model */
    uint64_t getModelSystemWeapon() const;

    /*! return a const pointer to the model array */
    const uint32_t* getModelArray() const;

    /*! return the equipment model in a specified equipment slot */
    uint32_t getModelForSlot( Common::GearModelSlot slot );

    /*! add amount to the currency of type */
    void addCurrency( Common::CurrencyType type, uint32_t amount );
    // Only reward payouts qualify. Conversions and direct balance changes use addCurrency.
    uint32_t addEarnedCurrency( Common::CurrencyType type, uint32_t amount, uint32_t cap = UINT32_MAX );

    /*! remove amount from the currency of type */
    void removeCurrency( Common::CurrencyType type, uint32_t amount );

    /*! return the current amount of crystals of type */
    uint32_t getCrystal( uint8_t type ) const;

    uint32_t currencyTypeToItem( Common::CurrencyType type ) const;

    void updateModels( Common::GearSetSlot equipSlotId, const Item& item );

    Common::GearModelSlot equipSlotToModelSlot( Common::GearSetSlot slot );

    bool getFreeInventoryContainerSlot( Inventory::InventoryContainerPair& containerPair ) const;

    void insertInventoryItem( Common::InventoryType type, uint16_t slot, const ItemPtr item );

    /*!
    * Collect real item handins from container
    * @param itemIds a vector of each catalog id to collect
    * @return true if all items were handed in
    */
    bool collectHandInItems( std::vector< uint32_t > itemIds );

    struct SoldItem
    {
      ItemPtr item;
      uint32_t quantity;
      uint32_t unitPrice;
      uint32_t shopId;
    };

    void addSoldItem( SoldItem sale );
    std::deque< SoldItem >& getSoldItems();

    void clearSoldItems();

    // Class / Job / Exp
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! returns the level of the currently active class / job */
    uint8_t getLevel() const override;

    void setLevelSync( uint8_t level );

    /*! returns the level of the provided class / job */
    uint8_t getLevelForClass( Common::ClassJob classJobId ) const;

    /*! \return the first class of the player */
    Common::ClassJob getFirstClass() const;

    /*! returns if the classjob is unlocked */
    bool isClassJobUnlocked( Common::ClassJob classJob ) const;

    void updateFcBonuses( uint64_t now );
    void gainSpiritbond( World::Spiritbond::Activity source, unsigned contentLevel, unsigned partySize = 1 );
    World::RestedExp& restedExp() { return m_restedExp; }
    World::ExpChain& expChain() { return m_expChain; }
    uint32_t getRestPoint() const { return m_restedExp.seconds; }

    /*! returns the exp of the currently active class / job */
    uint32_t getCurrentExp() const;

    /*! sets the exp of the currently active class / job */
    void setCurrentExp( uint32_t amount );

    /*! set level on the currently active class / job to given level */
    void setLevel( uint8_t level );

    /*! set level on the provided class / job to given level */
    void setLevelForClass( uint8_t level, Common::ClassJob classjob );

    /*! change class or job to given class / job */
    void setClassJob( Common::ClassJob classJob );

    /*! returns a pointer to the class array */
    ClassList& getClassArray();

    /*! returns a pointer to the exp array */
    ExpList& getExpArray();

    // Base Look / Stats / Params
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! return the birth day */
    uint8_t getBirthDay() const;

    /*! return the birth month */
    uint8_t getBirthMonth() const;

    /*! return the guardian diety Id */
    uint8_t getGuardianDeity() const;

    /*! get look at specified index */
    uint8_t getLookAt( uint8_t index ) const;

    /*! return the race */
    uint8_t getRace() const;

    /*! return gender 0 male, 1 female */
    uint8_t getGender() const;

    /*! return the id of the home town */
    uint8_t getStartTown() const;

    /*! return the voice id */
    uint8_t getVoiceId() const;

    /*! return the grand company */
    uint8_t getGc() const;

    /*! return the grand company rank */
    const std::array< uint8_t, 3 >& getGcRankArray() const;

    /*! set look at index */
    void setLookAt( uint8_t index, uint8_t value );

    /*! set the voice Id */
    void setVoiceId( uint8_t voiceId );

    /*! set the grand company */
    void setGrandCompany( uint8_t gc );

    /*! set the grand company rank */
    void setGrandCompanyRankAt( uint8_t index, uint8_t rank );

    /*! returns true if the player is currently in combat */
    bool isInCombat() const;

    void setHaymakerUntil( uint64_t until ) { m_haymakerUntil = until; }
    bool canHaymaker( uint64_t now ) const { return now < m_haymakerUntil; }
    void setReprisalUntil( uint64_t until ) { m_reprisalUntil = until; }
    bool canReprisal( uint64_t now ) const { return now < m_reprisalUntil; }

    /*! return current online status depending on current state / activity */
    Common::OnlineStatus getOnlineStatus() const;

    /*! gets the players territoryTypeId */
    uint32_t getPrevTerritoryTypeId() const;

    void updatePrevTerritory();
    bool setInstanceReturn( uint32_t popRangeId );

    /*! return the characterId */
    uint64_t getCharacterId() const;

    /*! return max hp */
    uint32_t getMaxHp();

    /*! return max mp */
    uint32_t getMaxMp();

    /*! return a players total play time */
    uint32_t getPlayTime() const;

    /*! return true if the player has "new adventurere" status */
    bool isNewAdventurer() const;

    /*! change the players "new adventurere" status */
    void setNewAdventurer( bool state );

    /*! sets the list of current online status */
    void setOnlineStatusMask( uint64_t status );

    /*! sets the list of current online status */
    void setOnlineStatusCustomMask( uint64_t status );

    /*! returns the current online status */
    uint64_t getOnlineStatusCustomMask() const;

    void addOnlineStatus( Common::OnlineStatus status );
    void addOnlineStatus( const std::vector< Common::OnlineStatus >& status );
    void removeOnlineStatus( Common::OnlineStatus status );
    void removeOnlineStatus( const std::vector< Common::OnlineStatus >& status );

    /*! returns the current online status */
    uint64_t getOnlineStatusMask() const;

    uint64_t getFullOnlineStatusMask() const;

    /*! query teleport of a specified type */
    void teleportQuery( uint16_t aetheryteId, bool useAetheryteTicket );

    Common::PlayerTeleportQuery getTeleportQuery() const;

    void clearTeleportQuery();

    void setDyeingInfo( uint32_t itemToDyeContainer, uint32_t itemToDyeSlot, uint32_t dyeBagContainer, uint32_t dyeBagSlot );
    void dyeItemFromDyeingInfo();

    void setGlamouringInfo( uint32_t itemToGlamourContainer, uint32_t itemToGlamourSlot, uint32_t glamourBagContainer, uint32_t glamourBagSlot, bool shouldGlamour );
    void glamourItemFromGlamouringInfo();

    /*! get player's title list (available titles) */
    TitleList& getTitleList();

    /*! get player's active title */
    uint16_t getTitle() const;

    /*! add title to player title list */
    void addTitle( uint16_t titleId );

    /*! change player's active title */
    void setTitle( uint16_t titleId );

    /*! get player's achievement data */
    const AchievementData& getAchievementData() const;

    /*! set player's achievement data */
    void setAchievementData( const AchievementData& achievementData );

    /*! set number of gear sets */
    void setMaxGearSets( uint8_t amount );

    /*! add a gear set */
    void addGearSet();

    /*! get number of gear sets */
    uint8_t getMaxGearSets() const;

    /*! change gear param state */
    void setConfigFlags( uint16_t state );

    /*! get gear param state */
    uint8_t getConfigFlags() const;

    /*! mount the specified setMount and send the packets */
    void setMount( uint32_t mountId );

    void setCompanion( uint8_t id );

    uint8_t getCurrentCompanion() const;

    /*! get the current setMount */
    uint8_t getCurrentMount() const;

    /*! set current persistent emote */
    void setPersistentEmote( uint32_t emoteId );

    /*! get current persistent emote */
    uint32_t getPersistentEmote() const;

    const PosePreferences& getPosePreferences() const;
    void setPosePreference( uint32_t stance, uint32_t pose );
    bool setActivePose( uint32_t stance, uint32_t pose );

    void calculateStats() override;

    float getPhysicalWeaponDamage() override;

    float getMagicalWeaponDamage() override;

    // Aetheryte / Action / Attribute bitmasks
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! register aetheryte aetheryteId and send update */
    void registerAetheryte( uint8_t aetheryteId );

    /*! check if aetheryte is already registered */
    bool isAetheryteRegistered( uint8_t aetheryteId ) const;

    /*! return aetheryte mask */
    uint8_t getAetheryteMaskAt( uint8_t index ) const;

    /*! return a pointer to the aetheryte unlock bitmask array */
    AetheryteList& getAetheryteArray();

    World::AetherCurrents& aetherCurrents() { return m_aetherCurrents; }

    bool registerChocoboTaxiStand( uint16_t standId );
    const ChocoboTaxiStandList& getChocoboTaxiStands() const;
    const std::string& getBuddyName() const { return m_buddyName; }
    BattleBuddy& battleBuddy() { return m_battleBuddy; }
    SummonedPet& summon() { return m_summon; }
    const SummonedPet& summon() const { return m_summon; }
    const BattleBuddy& battleBuddy() const { return m_battleBuddy; }
    void setBuddyName( const std::string& name ) { m_buddyName = name; }

    /*! set homepoint */
    void setHomepoint( uint8_t aetheryteId );

    /*! get homepoint */
    uint8_t getHomepoint() const;

    /*! return a reference to the discovery bitmask array */
    Discovery& getDiscoveryBitmask();

    /*! helper/debug function to reset all discovered areas */
    void resetDiscovery();

    /*! get a reference to the howto bitmask array */
    HowToList& getHowToArray();

    /*! update bitmask for how-to's seen */
    void updateHowtosSeen( uint32_t howToId );

    /*! learn an action / update the unlock bitmask. */
    void setRewardFlag( Common::UnlockEntry unlockId );

    /*! helper/debug function to fill unlock bitmask */
    void fillRewardFlags();

    void setBorrowAction( uint8_t slot, uint32_t action );

    BorrowAction& getBorrowAction();
    const PhysicalBonus& getPhysicalBonus() const;
    bool allocateAttribute( uint32_t job, uint32_t index, uint32_t amount );
    bool resetAttributes();

    /*! Update one Orchestrion roll and notify its owner if it changed. */
    bool setOrchestrionRoll( uint32_t songId, bool unlocked, uint32_t itemId );

    /*! check if an action is already unlocked in the bitmask. */
    bool hasReward( Common::UnlockEntry unlockId ) const;

    /*! check if a mount is already unlocked in the bitmask. */
    bool hasMount( uint32_t mountId ) const;

    /*! return a const reference to the unlock bitmask array */
    const UnlockList& getUnlockBitmask() const;

    /*! return a const reference to the orchestrion bitmask array */
    const OrchestrionList& getOrchestrionBitmask() const;

    /*! set orchestrion bitmask array */
    void setOrchestrionBitmask( const OrchestrionList& orchestrion );

    const TripleTriadCards& getTripleTriadCards() const { return m_tripleTriadCards; }
    bool claimTripleTriadCard( Db::Transaction& tx, uint16_t cardId );

    /*! unlock a mount */
    void unlockMount( uint32_t mountId );

    /*! unlock a companion */
    void unlockCompanion( uint32_t companionId );

    /*! return a reference to the minion guide bitmask array */
    MinionList& getMinionGuideBitmask();

    /*! return a reference to the setMount guide bitmask array */
    MountList& getMountGuideBitmask();

    void processActions() override;

    bool hasQueuedAction() const;

    void setQueuedAction( World::Action::ActionPtr pAction );

    void setLastActionTick( uint64_t tick );

    uint64_t getLastActionTick() const;

    void setRecastGroup( uint8_t index, float time );

    float getRecastGroup( uint8_t index ) const;
    std::array< float, 80 > getRecastGroups() const;
    const std::array< float, 80 >& getRecastGroupsMax() const;

    void resetRecastGroups();

    // Spawn handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! initialize the spawnId queue */
    void initSpawnIdQueue();

    /*! get the spawn id mapped to a specific actorId */
    bool canSpawnGroup( size_t count ) const;
    bool hasSpawnedActor( uint32_t actorId ) const;
    uint8_t getSpawnIdForActorId( uint32_t actorId, uint8_t ordinal = 0 );

    /*! frees the spawnId assigned to the given actor */
    void freePlayerSpawnId( uint32_t actorId, uint8_t ordinal = 0 );

    /*! checks if the given spawn id is valid */
    bool isActorSpawnIdValid( uint8_t spawnId );

    /*! send spawn packets to pTarget */
    void spawn( PlayerPtr pTarget ) override;

    /*! send despawn packets to pTarget */
    void despawn( PlayerPtr pTarget ) override;

    // Player State Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /* return a const pointer to the state flag array */
    const Condition& getConditions() const;

    /* set a specified state flag */
    void setCondition( Common::PlayerCondition flag );

    /* set a specified state flag */
    void setConditions( const std::vector< Common::PlayerCondition >& flags );

    /* check if a specified flag is set */
    bool hasCondition( Common::PlayerCondition flag ) const;

    /* reset a specified flag */
    void removeCondition( Common::PlayerCondition flag );

    bool isInCutscene() const;
    bool isOccupiedByEvent() const;
    void refreshEventConditions( bool freePlayer = true );

    /*! return the userlevel */
    uint8_t getUserLevel() const;

    // Player Database Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! generate the update sql based on update flags */
    void updateSql();

    // A logical player operation has one commit point, including nested item grants.
    bool commitChange( const std::function< bool( Db::Transaction& ) >& work );
    bool changing() const { return m_change != nullptr; }
    void afterCommit( std::function< void() > publish );
    void changeStack( const ItemPtr& item, uint32_t quantity );
    void changeSlot( const ItemContainerPtr& container, uint16_t slot, const ItemPtr& item );

    /*! initialize player data from db, by character id */
    bool loadFromDb( uint64_t characterId, bool forLogin );

    /*! unload player from logout */
    void unload();

    /*! load achievement data */
    bool loadAchievements();

    /*! load active class data */
    bool loadClassData();

    /*! load search info */
    bool loadSearchInfo();

    /*! load hunting log entries */
    bool loadHuntingLog();

    /*! load friendlist */
    bool loadFriendList();

    /*! load blacklist */
    bool loadBlacklist();

    /*! update latest sync with db */
    bool syncLastDBWrite();

    /*! get latest db write timestamp */
    uint64_t getLastDBWrite() const;

    // Player Network Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    /*! send the entire inventory sequence */
    void sendInventory();

    /*! send the gear inventory */
    void sendGearInventory();

    /*! returns true if loading is complete ( 0x69 has been received ) */
    bool isLoadingComplete() const;

    /*! set the loading complete bool */
    void setLoadingComplete( bool bComplete );

    void setSearchInfo( uint8_t selectRegion, uint8_t selectClass, const char* searchMessage );

    const char* getSearchMessage() const;

    uint8_t getSearchSelectRegion() const;

    uint8_t getSearchSelectClass() const;

    bool isDirectorInitialized() const;

    void setDirectorInitialized( bool isInitialized );

    // Housing Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    void setLandFlags( uint8_t permissionSet, uint32_t landFlags, Common::LandIdent ident );

    // Player Battle Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    void resetEnemyLetters();
    void sendCallForHelp( uint32_t callerId, const std::vector< uint32_t >& helpers );

    // The target ranking uses absolute enmity. The attacker list uses percentages.
    struct EnmityDisplay
    {
      uint32_t target = 0;
      std::vector< std::pair< uint32_t, uint32_t > > ranking;
      std::vector< std::pair< uint32_t, uint8_t > > attackers;
    };
    EnmityDisplay& enmityDisplay() { return m_enmityDisplay; }

    void hateListAdd( const BNpc& bnpc );
    void hateListRemove( const BNpc& bnpc );

    bool hateListHasEntry( const BNpc& bnpc );

    std::vector< CharaPtr > getHateList() override;

    const std::map< uint32_t, uint8_t >& getActorIdToHateSlotMap();

    void hateListLetterUpdate( const BNpc& bnpc );

    bool isLogin() const;

    void setIsLogin( bool bIsLogin );

    uint32_t getPrevTerritoryId() const;

    uint8_t getGmRank() const;

    void setGmRank( uint8_t rank );

    bool getGmInvis() const;

    void setGmInvis( bool invis );

    bool isActingAsGm() const;

    uint8_t getMode() const;

    void setMode( uint8_t mode );

    void setAutoattack( bool mode );

    bool isAutoattackOn() const;

    void onMobAggro( const BNpc& bnpc );
    void onMobDeaggro( const BNpc& bnpc );

    // Content Finder handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    World::DutyProgress& getDutyProgress();
    World::LeveJournal& getLeveJournal() { return m_leveJournal; }

    /*! Get the time when the player can register in Content Finder again. */
    uint32_t getCFPenaltyTimestamp() const;

    /*! Set an unix time when the player can register into content finder again. */
    void setCFPenaltyTimestamp( uint32_t timestamp );

    uint32_t getCFPenaltyMinutes() const;

    void setCFPenaltyMinutes( uint32_t minutes );

    void setEorzeaTimeOffset( uint64_t timestamp );

    //////////////////////////////////////////////////////////////////////////////////////////////////////
    // Database
    void updateDbAllQuests() const;

    void deleteDbQuest( uint16_t questId ) const;

    void insertDbQuest( uint16_t questId, uint8_t index, uint8_t seq ) const;

    void insertDbQuest( const World::Quest& quest, uint8_t index ) const;

    void updateDbSearchInfo() const;

    void updateDbClass() const;

    void insertDbClass( const uint8_t classJobIndex, uint8_t level = 1 ) const;

    void updateDbMonsterNote();

    void updateDbFriendList();

    void updateDbBlacklist();

    void updateDbAchievement();

    void updateDbChara() const;

    ///////////////////////////////////////////////////////////////////////////////////////////////////

    void setMarkedForRemoval( bool removal = true );

    bool isMarkedForRemoval() const;

    void setOnEnterEventDone( bool isDone );

    bool isOnEnterEventDone() const;

    /*! gets the next available obj count */
    uint8_t getNextObjSpawnIndexForActorId( uint32_t actorId );

    /*! resets the players obj count */
    void resetObjSpawnIndex();

    /*! frees an obj count to be used by another eobj */
    void freeObjSpawnIndexForActorId( uint32_t actorId );

    /*! checks if a spawn index is valid */
    bool isObjSpawnIndexValid( uint8_t index );


    // Inventory Handling
    //////////////////////////////////////////////////////////////////////////////////////////////////////
    void initInventory();

    void setRunning( bool isRunning );
    bool isRunning() const;

    using InvSlotPair = std::pair< uint16_t, int8_t >;
    using InvSlotPairVec = std::vector< InvSlotPair >;

    ItemPtr createItem( uint32_t catalogId, uint32_t quantity = 1, bool isHq = false );

    bool loadInventory();
    void rebuildEquipmentModels();
    // Returns the previous contents of each changed slot for the client move/swap batch.
    using GearSetChanges = std::map< InvSlotPair, ItemPtr >;
    bool applyGearSet( uint32_t contextId, const uint16_t ( &storage )[ Common::SoulCrystal + 1 ],
                       const int16_t ( &indices )[ Common::SoulCrystal + 1 ] );

    InvSlotPairVec getSlotsOfItemsInInventory( uint32_t catalogId );

    InvSlotPair getFreeBagSlot();

    InvSlotPair getFreeContainerSlot( uint32_t containerId );

    ItemPtr addItem( uint32_t catalogId, uint32_t quantity = 1, bool isHq = false, bool silent = false,
                     bool canMerge = true, const Item* soldEquipment = nullptr );
    bool removeItem( uint32_t catalogId, uint32_t quantity = 1, bool isHq = false );
    void moveItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot );
    // Returns the displaced item's actual destination, or slot -1 on failure.
    InvSlotPair swapItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot );
    void discardItem( uint16_t fromInventoryId, uint16_t fromSlotId );
    void splitItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot, uint16_t splitCount );
    void mergeItem( uint16_t fromInventoryId, uint16_t fromSlotId, uint16_t toInventoryId, uint16_t toSlot );
    ItemPtr getItemAt( uint16_t containerId, uint16_t slotId );
    bool isValidInventoryContainer( uint16_t containerId ) const;
    bool updateContainer( uint16_t storageId, uint16_t slotId, ItemPtr pItem );

    /*! calculate and return player ilvl based off equipped gear */
    uint16_t calculateItemLevel();


    /*! calculate bonus stats from gear */
    void calculateBonusStats();

    ItemPtr getEquippedWeapon();

    /*! return the current amount of currency of type */
    uint32_t getCurrency( Common::CurrencyType type );

    void writeInventory( Common::InventoryType type );

    void writeItem( ItemPtr pItem ) const;

    void writeCurrencyItem( Common::CurrencyType type );

    void deleteItemDb( ItemPtr pItem ) const;

    /*! return the crystal amount of currency of type */
    uint32_t getCrystal( Common::CrystalType type );

    /*! add amount to the crystal of type */
    void addCrystal( Common::CrystalType type, uint32_t amount );

    /*! remove amount from the crystals of type */
    void removeCrystal( Common::CrystalType type, uint32_t amount );

    bool isObtainable( uint32_t catalogId, uint8_t quantity );
    bool canReceiveItems( const std::map< uint32_t, uint32_t >& items );

    uint32_t getNextInventorySequence();

    bool findFirstItemWithId( uint32_t catalogId, Inventory::InventoryContainerPair& location, std::initializer_list< Common::InventoryType > bags = { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3 } );

    uint16_t getFreeSlotsInBags();

    void setActiveLand( uint8_t land, uint8_t ward );
    Common::ActiveLand getActiveLand() const;

    ItemPtr dropInventoryItem( Common::InventoryType storageId, uint8_t slotId );

    //////////////////////////////////////////////////////////////////////////////////////////////////////

    using FriendListIDVec = std::array< uint64_t, 200 >;
    using FriendListDataVec = std::array< Common::HierarchyData, 200 >;
    using BlacklistIDVec = std::array< uint64_t, 200 >;

    Common::HuntingLogEntry& getHuntingLogEntry( uint8_t index );

    uint64_t getPartyId() const;
    bool markTarget( uint32_t index, uint64_t target );
    void clearTargetMarks( uint32_t removedId = 0 );
    void setPartyId( uint64_t partyId );

    FriendListIDVec& getFriendListId();
    FriendListDataVec& getFriendListData();

    BlacklistIDVec& getBlacklistId();

    uint64_t m_lastMoveTime{};
    uint8_t m_lastMoveflag{};

    void setFalling( bool state, const Common::Vector3& pos, bool ignoreDamage = false );
    bool isFalling() const;

    // todo: sort this requestkey pcsearch mess
    void setLastPcSearchResult( std::vector< uint32_t > result );
    std::vector< uint32_t >& getLastPcSearchResult();

    const Common::Vector3& getPrevPos() const;
    float getPrevRot() const;

    bool isConnected() const;
    void setConnected( bool isConnected );

    const Common::CharaLandData& getCharaLandData( Common::LandFlagsSlot slot ) const;

    void setPos( const Common::Vector3& pos, bool broadcastUpdate = true, bool sendPacketToSelf = false ) override;

    void setPos( float x, float y, float z, bool broadcastUpdate = true, bool sendPacketToSelf = false ) override;

  private:
    bool changeMainHand( uint16_t tab, uint16_t index, bool preferArmory );
    bool applyEquipment( std::optional< uint32_t > gearSetContext, const uint16_t ( &storage )[ Common::SoulCrystal + 1 ],
                         const int16_t ( &indices )[ Common::SoulCrystal + 1 ], bool preferArmory );

    using InventoryMap = std::map< uint16_t, ItemContainerPtr >;

    void applyConditions( const Condition& next );

    uint64_t m_lastDBWrite = 0;

    bool m_bIsLogin;

    uint64_t m_characterId; // This id will be the name of the folder for character settings in "My Games"

    uint8_t m_mode{};

    // falling logic
    bool m_falling;

    // keep track of movement state of player
    bool m_running{false};
    Common::Vector3 m_initialFallPos{};

    bool m_markedForRemoval;

    bool m_directorInitialized;

    bool m_onEnterEventDone;

    uint32_t m_inventorySequence{};

    World::Action::ActionPtr m_pQueuedAction;
    uint64_t m_lastActionTick;
    uint64_t m_haymakerUntil{};
    uint64_t m_reprisalUntil{};
    std::array< uint64_t, 80 > m_recastEnd{};
    std::array< float, 80 > m_recastMax{};

    PlayerChange* m_change = nullptr;
    void flushInventory( Common::InventoryType type );
    ItemPtr grantItem( uint32_t catalogId, uint32_t quantity, bool isHq, bool silent, bool canMerge, const Item* soldEquipment );
    bool takeItem( uint32_t catalogId, uint32_t quantity, bool isHq );
    InventoryMap m_storageMap;

    Common::Vector3 m_prevPos{};
    uint32_t m_prevTerritoryTypeId{};
    uint32_t m_prevTerritoryId{};
    float m_prevRot{};

    uint8_t m_voice{};

    uint8_t m_equippedMannequin;

    uint64_t m_modelMainWeapon;
    uint64_t m_modelSubWeapon;
    uint64_t m_modelSystemWeapon{};

    bool m_bNewGame{};

    uint8_t m_guardianDeity{};
    uint8_t m_birthDay{};
    uint8_t m_birthMonth{};

    struct RetainerInfo
    {
      uint32_t retainerId;
      char retainerName[32];
      uint32_t createUnixTime;
      bool isActive;
      bool isRename;
      uint8_t status;
    } m_retainerInfo[8]{};

    AchievementData m_achievementData{};
    
    uint16_t m_activeTitle{};
    TitleList m_titleList{};
    HowToList m_howTo{};
    MinionList m_minionGuide{};
    TripleTriadCards m_tripleTriadCards{};
    MountList m_mountGuide{};
    QuestComplete m_questCompleteFlags{};
    World::TribalJournal m_tribalJournal{};
    bool loadTribalJournal();
    void saveTribalJournal() const;
    World::DutyProgress m_dutyProgress;
    World::LeveJournal m_leveJournal;
    Discovery m_discovery{};
    AetheryteList m_aetheryte{};
    World::AetherCurrents m_aetherCurrents;
    UnlockList m_unlocks{};
    OrchestrionList m_orchestrion{};
    ClassList m_classArray{};
    ExpList m_expArray{};
    std::array< uint32_t, 5 > getFcStatBonusSnapshot() const;
    std::array< uint32_t, 5 > m_fcStatBonuses{};
    uint64_t m_fcBonusCheckedAt{};
    World::RestedExp m_restedExp{};
    World::ExpChain m_expChain{};
    Condition m_condition{};
    bool m_ownsRangeCondition{ false };

    Common::ClassJob m_firstClass{};

    uint8_t m_homePoint;
    uint8_t m_startTown;
    uint16_t m_townWarpFstFlags;

    uint32_t m_playTime;
    uint8_t m_openingSequence{0};

    uint16_t m_itemLevel{0};
    std::map< uint32_t, Event::EventHandlerPtr > m_eventHandlerMap;

    static constexpr uint8_t LetterCount = 26;
    uint8_t m_nextLetter{};
    std::array< uint32_t, LetterCount > m_enemyLetters{};
    uint8_t assignEnemyLetter( uint32_t enemyId, uint8_t& slotsLeft );
    std::map< uint32_t, uint8_t > m_actorIdTohateSlotMap;
    EnmityDisplay m_enmityDisplay;

    std::array< World::Quest, 30 > m_quests;
    std::array< World::QuestNotices, 30 > m_questNotices;
    World::QuestTracker m_questTracking;


    uint8_t m_gmRank{};
    bool m_gmInvis{false};

    uint8_t m_configFlags{};

    bool m_bLoadingComplete;
    bool m_bAutoattack;

    bool m_bIsConnected;

    bool m_bNewAdventurer{};
    uint64_t m_onlineStatus;
    uint64_t m_onlineStatusCustom;

    // search info
    char m_searchMessage[193]{}; // searchmessage to show in profile
    uint8_t m_searchSelectRegion{}; // regions selected to show up in profile
    uint8_t m_searchSelectClass{}; // class selected to show up in profile

    // shop info
    std::deque< SoldItem > m_soldItems;

    // housing info
    Common::CharaLandData m_charaLandData[2]{};

  private:

    Common::ActiveLand m_activeLand{};

    // gc info
    uint8_t m_gc{};
    std::array< uint8_t, 3 > m_gcRank{};

    // content finder info
    uint32_t m_cfPenaltyUntil{}; // unix time

    uint8_t m_companionId{};
    uint32_t m_mount;
    uint32_t m_emoteMode;
    PosePreferences m_posePreferences{};

    Common::PlayerTeleportQuery m_teleportQuery{};

    struct PlayerDyeingInfo
    {
      uint32_t itemToDyeContainer;
      uint32_t itemToDyeSlot;
      uint32_t dyeBagContainer;
      uint32_t dyeBagSlot;
    } m_dyeingInfo{};

    struct PlayerGlamouringInfo
    {
      uint32_t itemToGlamourContainer;
      uint32_t itemToGlamourSlot;
      uint32_t glamourBagContainer;
      uint32_t glamourBagSlot;
      bool shouldGlamour;
    } m_glamouringInfo{};

    Common::Util::SpawnIndexAllocator< uint8_t > m_objSpawnIndexAllocator;
    Common::Util::SpawnIndexAllocator< uint8_t, uint64_t > m_actorSpawnIndexAllocator;

    std::array< Common::HuntingLogEntry, Common::ARRSIZE_MONSTERNOTE > m_huntingLogEntries{};

    std::array< BorrowAction, Common::ARRSIZE_CLASSJOB > m_borrowActions{};
    std::array< PhysicalBonus, Common::ARRSIZE_CLASSJOB > m_physicalBonuses{};
    void refreshAttributes();
    std::array< uint32_t, 14 > m_targetMarks{};
    void sendTargetMark( uint32_t sender, uint32_t slot );
    void applyTargetMark( uint32_t sender, uint32_t index, uint32_t target );

    FriendListIDVec m_friendList{};
    FriendListDataVec m_friendInviteList{};

    BlacklistIDVec m_blacklist{};

    uint64_t m_partyId;
    std::vector< uint32_t > m_lastPcSearch;
    ChocoboTaxiStandList m_chocoboTaxiStands{};
    std::string m_buddyName;
    BattleBuddy m_battleBuddy;
    SummonedPet m_summon;

    bool addQuest( const World::Quest& quest );

    void addQuestTracking( uint8_t idx );

    void removeQuestTracking( int8_t idx );

    int8_t getFreeQuestSlot();

    bool performResting();
  };

}
