#include "Timepoint.h"
#include <Navi/NavPolicy.h>
#include "TimelineActor.h"
#include "TimelinePack.h"
#include "Encounter.h"

#include <Action/Action.h>

#include <Actor/BNpc.h>
#include <Actor/Chara.h>
#include <Actor/EventObject.h>
#include <Actor/Player.h>

#include <AI/Controller/Controller.h>
#include <AI/Controller/BNpcHomingController.h>
#include <AI/Controller/BNpcOverworldController.h>

#include <Network/PacketDef/Zone/ServerZoneDef.h>

#include <Event/Director.h>

#include <Manager/ActionMgr.h>
#include <Manager/FateMgr.h>
#include <Manager/PlayerMgr.h>
#include <Manager/MgrUtil.h>

#include <Random/RNGMgr.h>

#include <Service.h>

#include <Territory/QuestBattle.h>
#include <Territory/InstanceContent.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>

#include <Network/CommonActorControl.h>
#include <Network/Util/PacketUtil.h>

namespace Sapphire::World::Encounter
{
  TimepointDataBattleTalk::TimepointDataBattleTalk( const nlohmann::json& data ) :
    TimepointData( TimepointDataType::BattleTalk ),
    m_battleTalkId( data.at( "battleTalkId" ).get< uint32_t >() ),
    m_nameId( data.at( "nameId" ).get< uint32_t >() ),
    m_talkerRef( data.at( "talkerActorName" ).get< std::string >() ),
    m_length( data.at( "length" ).get< uint32_t >() ),
    m_params( data.value( "params", std::vector< uint32_t >{} ) )
  {
    const auto& kind = data.at( "kind" );
    if( !kind.is_number_integer() || kind < 0 || kind > UINT8_MAX || m_params.size() > 8 )
      throw std::invalid_argument( "Invalid battle talk kind or argument count" );
    m_kind = kind.get< uint8_t >();
  }

  TimepointDataEObjTimeline::TimepointDataEObjTimeline( const nlohmann::json& data ) : TimepointData( TimepointDataType::SetEObjTimeline ),
                                                                                       m_target( data.at( "target" ).get< std::string >() )
  {
    auto mask = [ & ]( const char* key ) -> uint32_t {
      if( !data.contains( key ) )
        return 0;
      const auto& value = data.at( key );
      if( !value.is_number_integer() || value < 0 || value > UINT32_MAX )
        throw std::invalid_argument( "Invalid animation mask for " + m_target );
      return value.get< uint32_t >();
    };
    const bool absolute = data.contains( "mask" );
    if( absolute == ( data.contains( "clearMask" ) || data.contains( "setMask" ) ) )
      throw std::invalid_argument( "Expected either mask or clearMask/setMask for " + m_target );
    m_ifAnyMask = mask( "ifAnyMask" );
    m_clearMask = absolute ? UINT32_MAX : mask( "clearMask" );
    m_setMask = mask( absolute ? "mask" : "setMask" );
  }

  void TimepointDataEObjTimeline::apply( Entity::EventObject& object ) const
  {
    const auto current = object.getAnimation();
    if( !m_ifAnyMask || ( current & m_ifAnyMask ) )
      object.setAnimation( ( current & ~m_clearMask ) | m_setMask );
  }

  const TimepointDataPtr Timepoint::getData() const
  {
    return m_pData;
  }

  void Timepoint::reset( TimepointState& state ) const
  {
    state.m_startTime = 0;
    state.m_lastTick = 0;
    state.m_finished = false;
  }

  void Timepoint::from_json( const nlohmann::json& json, const std::unordered_map< std::string, TimelineActor >& actors, uint32_t selfLayoutId )
  {
    const static std::unordered_map< std::string, TimepointDataType > timepointTypeMap =
            {
                    { "idle", TimepointDataType::Idle },
                    { "castAction", TimepointDataType::CastAction },
                    { "setPos", TimepointDataType::SetPos },
                    { "actionTimeline", TimepointDataType::ActionTimeline },

                    { "logMessage", TimepointDataType::LogMessage },
                    { "battleTalk", TimepointDataType::BattleTalk },

                    { "directorVar", TimepointDataType::DirectorVar },
                    { "directorSeq", TimepointDataType::DirectorSeq },
                    { "directorFlags", TimepointDataType::DirectorFlags },

                    { "bNpcDespawn", TimepointDataType::BNpcDespawn },
                    { "bNpcSpawn", TimepointDataType::BNpcSpawn },
                    { "bNpcSpawner", TimepointDataType::BNpcSpawner },
                    { "setEObjTimeline", TimepointDataType::SetEObjTimeline },
                    { "transitionObjects", TimepointDataType::TransitionObjects },
                    { "bNpcFlags", TimepointDataType::BNpcFlags },
                    { "setEObjState", TimepointDataType::SetEObjState },
                    { "setBGM", TimepointDataType::SetBgm },

                    { "setTrigger", TimepointDataType::SetTrigger },
                    { "snapshot", TimepointDataType::Snapshot },
                    { "interruptAction", TimepointDataType::InterruptAction },
                    { "rollRNG", TimepointDataType::RollRNG },
                    { "mechanic", TimepointDataType::Mechanic },
                    { "setVar", TimepointDataType::SetVar },
                    { "bubbleText", TimepointDataType::BubbleText },
                    { "pathTo", TimepointDataType::PathTo },
                    { "npcYell", TimepointDataType::NpcYell } };

    const static std::unordered_map< std::string, VarOpId > opMap =
    {
      { "set", VarOpId::Set },
      { "add", VarOpId::Add },
      { "sub", VarOpId::Sub },
      { "mul", VarOpId::Mul },
      { "div", VarOpId::Div },
      { "mod", VarOpId::Mod },
      { "sll", VarOpId::Sll },
      { "srl", VarOpId::Srl },
      { "or",  VarOpId::Or },
      { "xor", VarOpId::Xor },
      { "nor", VarOpId::Nor },
      { "and", VarOpId::And }
    };

    const static std::unordered_map< std::string, Common::BNpcType > bnpcTypeMap =
    {
      { "bnpc", Common::BNpcType::Enemy },
      { "ally", Common::BNpcType::Friendly }// todo: rename this
    };

    const static std::unordered_map< std::string, ActionTargetType > actionTypeMap =
            {
                    { "none", ActionTargetType::None },
                    { "self", ActionTargetType::Self },
                    { "target", ActionTargetType::Target },
                    { "highestEnmity", ActionTargetType::HighestEnmity },
                    { "selectorPos", ActionTargetType::SelectorPos },
                    { "selectorTarget", ActionTargetType::SelectorTarget },
                    { "fixedPos", ActionTargetType::FixedPos },
                    { "timelineActor", ActionTargetType::TimelineActor } };

    const static std::unordered_map< std::string, SetPosType > setPosTypeMap =
    {
      { "absolute", SetPosType::Absolute },
      { "relative", SetPosType::Relative }
    };

    const static std::unordered_map< std::string, SetPosTargetType > setPosTargetTypeMap =
    {
      { "none",           SetPosTargetType::None },
      { "self",           SetPosTargetType::Self },
      { "target",         SetPosTargetType::Target },
      { "selectorPos",    SetPosTargetType::SelectorPos },
      { "selectorTarget", SetPosTargetType::SelectorTarget },
      { "fixedPos",       SetPosTargetType::FixedPos },
      { "timelineActor",  SetPosTargetType::TimelineActor }
    };

    const static std::unordered_map< std::string, PathToTargetType > pathToTargetTypeMap =
    {
      { "none",           PathToTargetType::None },
      { "target",         PathToTargetType::Target },
      { "selectorPos",    PathToTargetType::SelectorPos },
      { "selectorTarget", PathToTargetType::SelectorTarget },
      { "fixedPos",       PathToTargetType::FixedPos },
      { "timelineActor",  PathToTargetType::TimelineActor },
      { "serverPath",     PathToTargetType::ServerPath }
    };

    const static std::unordered_map< std::string, VarType > varTypeMap =
    {
      { "director", VarType::Director },
      { "custom",   VarType::Custom },
      { "pack",     VarType::Pack }
    };

    TimepointDataType tpType{ 0 };

    auto typeStr = json.at( "type" ).get< std::string >();
    if( auto it = timepointTypeMap.find( typeStr ); it != timepointTypeMap.end() )
      tpType = it->second;
    else
      throw std::runtime_error( fmt::format( "Timepoint::from_json unable to find timepoint by type: {}", typeStr ) );

    m_offset = json.value( "startTime", uint64_t{ 0 } );
    //m_overrideFlags = json.at( "overrideFlags" ).get< TimepointOverrideFlags >();
    m_description = json.value( "description", std::string{} );
    m_type = tpType;

    switch( tpType )
    {
      case TimepointDataType::CastAction:
      {
        // todo: CastAction
        // todo: parse and build callback funcs
        auto& dataJ = json.at( "data" );
        auto sourceRef = dataJ.at( "sourceActor" ).get< std::string >();
        auto actionId = dataJ.at( "actionId" ).get< uint32_t >();
        auto targetType = actionTypeMap.at( dataJ.at( "targetType" ).get< std::string >() );
        auto selectorRef = dataJ.at( "selectorName" ).get< std::string >();
        auto selectorIndex = dataJ.at( "selectorIndex" ).get< int32_t >();
        auto targetRef = dataJ.contains( "targetActor" ) ? dataJ.at( "targetActor" ).get< std::string >() : std::string( "" );
        auto pos = dataJ.contains( "pos" ) ? dataJ.at( "pos" ).get< std::vector< float > >() : std::vector< float >();

        if( pos.size() < 3 )
          pos.resize( 3 );

        auto pAction = std::make_shared< TimepointDataAction >( sourceRef, targetRef, actionId, targetType,
                                                               selectorRef, selectorIndex, pos[ 0 ], pos[ 1 ], pos[ 2 ] );
        pAction->m_fallbackPotency = dataJ.value( "fallbackPotency", uint16_t{ 0 } );
        pAction->m_faceHighestEnmity = dataJ.value( "faceHighestEnmity", false );
        m_pData = pAction;
      }
      break;
      case TimepointDataType::SetPos:
      {
        auto& dataJ = json.at( "data" );
        auto pos = dataJ.at( "pos" ).get< std::vector< float > >();
        auto rot = dataJ.at( "rot" ).get< float >();
        auto actorRef = dataJ.at( "actorName" ).get< std::string >();
        auto selectorName = dataJ.at( "selectorName" ).get< std::string >();
        auto selectorIndex = dataJ.at( "selectorIndex" ).get< int32_t >();
        auto targetType = setPosTargetTypeMap.at( dataJ.at( "targetType" ).get< std::string >() );
        auto posType = setPosTypeMap.at( dataJ.at( "positionType" ).get< std::string >() );
        auto targetRef = dataJ.contains( "targetActor" ) ? dataJ.at( "targetActor" ).get< std::string >() : std::string( "" );
        
        if( pos.size() < 3 )
          pos.resize( 3 );

        m_pData = std::make_shared< TimepointDataSetPos >( actorRef, targetRef, posType, targetType, MoveType::SetPos,
                                                           selectorName, selectorIndex,
                                                           pos[ 0 ], pos[ 1 ], pos[ 2 ], rot );
      }
      break;
      case TimepointDataType::ActionTimeline:
      {
        auto& dataJ = json.at( "data" );
        auto action = dataJ.at( "actionTimelineId" ).get< uint32_t >();
        auto actorRef = dataJ.at( "actorName" ).get< std::string >();

        m_pData = std::make_shared< TimepointDataActionTimeLine >( actorRef, action );
      }
      break;
      case TimepointDataType::LogMessage:
      {
        auto& dataJ = json.at( "data" );
        auto messageId = dataJ.at( "messageId" ).get< uint32_t >();
        auto params = dataJ.at( "params" ).get< std::vector< uint32_t > >();

        m_pData = std::make_shared< TimepointDataLogMessage >( messageId, params );
      }
      break;
      case TimepointDataType::BattleTalk:
      {
        auto pTalk = std::make_shared< TimepointDataBattleTalk >( json.at( "data" ) );
        if( !pTalk->m_talkerRef.empty() && actors.find( pTalk->m_talkerRef ) == actors.end() )
          throw std::invalid_argument( "Unknown battle talk speaker " + pTalk->m_talkerRef );
        m_pData = pTalk;
      }
      break;

      //
      // Directors
      //
      case TimepointDataType::DirectorVar:
      {
        auto& dataJ = json.at( "data" );
        auto index = dataJ.at( "idx" ).get< uint32_t >();
        auto val = dataJ.at( "val" ).get< uint32_t >();
        auto opStr = dataJ.at( "opc" ).get< std::string >();
        VarOpId op = opMap.at( opStr );

        auto pDirectorData = std::make_shared< TimepointDataDirector >( tpType, op );
        pDirectorData->m_data.index = index;
        pDirectorData->m_data.value.val = val;

        m_pData = pDirectorData;
      }
      break;
      case TimepointDataType::DirectorVarLR:
      {
        auto& dataJ = json.at( "data" );
        auto index = dataJ.at( "idx" ).get< uint32_t >();
        auto left = dataJ.at( "left" ).get< uint32_t >();
        auto right = dataJ.at( "right" ).get< uint32_t >();
        auto opStr = dataJ.at( "opc" ).get< std::string >();
        VarOpId op = opMap.at( opStr );

        auto pDirectorData = std::make_shared< TimepointDataDirector >( tpType, op );
        pDirectorData->m_data.index = index;
        pDirectorData->m_data.value.left = left;
        pDirectorData->m_data.value.right = right;

        m_pData = pDirectorData;
      }
      break;
      case TimepointDataType::DirectorSeq:
      {
        auto& dataJ = json.at( "data" );
        auto seq = dataJ.at( "val" ).get< uint32_t >();
        auto opStr = dataJ.at( "opc" ).get< std::string >();
        VarOpId op = opMap.at( opStr );

        auto pDirectorData = std::make_shared< TimepointDataDirector >( tpType, op );
        pDirectorData->m_data.seq = seq;

        m_pData = pDirectorData;
      }
      break;
      case TimepointDataType::DirectorFlags:
      {
        auto& dataJ = json.at( "data" );
        auto flags = dataJ.at( "val" ).get< uint32_t >();
        auto opStr = dataJ.at( "opc" ).get< std::string >();
        VarOpId op = opMap.at( opStr );

        auto pDirectorData = std::make_shared< TimepointDataDirector >( tpType, op );
        pDirectorData->m_data.flags = flags;

        m_pData = pDirectorData;
      }
      break;

      //
      // Status Effects
      //
      case TimepointDataType::AddStatusEffect:
      case TimepointDataType::RemoveStatusEffect:
      {
        // todo: add/remove status effects
      }
      break;

      case TimepointDataType::BNpcDespawn:
      {
        auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "despawnActor" ).get< std::string >();

        uint32_t layoutId = Common::INVALID_GAME_OBJECT_ID;
        if( auto it = actors.find( actorRef ); it != actors.end() )
          layoutId = it->second.m_layoutId;
        else
          throw std::runtime_error( fmt::format( std::string( "Timepoint::from_json: BNpcDespawn invalid actor ref: {}" ), actorRef ) );

        m_pData = std::make_shared< TimepointDataBNpcDespawn >( layoutId );
      }
      break;
      case TimepointDataType::BNpcSpawn:
      {
        const auto& data = json.at( "data" );
        const auto& actor = actors.at( data.at( "spawnActor" ).get< std::string >() );
        const auto mask = data.contains( "flagsMask" ) && !data.at( "flagsMask" ).is_null()
                                  ? data.at( "flagsMask" ).get< uint32_t >()
                                  : ( data.contains( "flags" ) ? UINT32_MAX : 0u );
        auto invincibility = Common::InvincibilityNone;
        if( data.contains( "invulnType" ) && !data.at( "invulnType" ).is_null() )
          invincibility = data.at( "invulnType" ).get< Common::InvincibilityType >();
        auto pSpawn = std::make_shared< TimepointDataBNpcSpawn >( actor.getLayoutId(), data.value( "flags", 0u ), mask,
                                                                  invincibility, Common::BNpcType::Enemy );
        // Older timelines carry an unused object placeholder in this field.
        if( auto source = data.find( "hateSource" ); source != data.end() && source->is_string() )
          pSpawn->m_hateSource = source->get< std::string >();
        pSpawn->m_engageActor = data.value( "engageActor", std::string{} );
        if( !pSpawn->m_engageActor.empty() && ( actors.at( pSpawn->m_engageActor ).getType() != TimelineActorType::BattleNpc ||
                                                actors.at( pSpawn->m_engageActor ).getLayoutId() == actor.getLayoutId() || !pSpawn->m_hateSource.empty() ) )
          throw std::invalid_argument( "Invalid engagement target" );
        if( actor.getType() != TimelineActorType::BattleNpc ||
            ( !pSpawn->m_hateSource.empty() && actors.at( pSpawn->m_hateSource ).getType() != TimelineActorType::BattleNpc ) )
          throw std::invalid_argument( "Invalid BNpc spawn or hate source" );
        m_pData = pSpawn;
      }
      break;
      case TimepointDataType::BNpcSpawner:
      {
        const auto& data = json.at( "data" );
        const auto& actor = actors.at( data.at( "spawnActor" ).get< std::string >() );
        auto owner = std::find_if( actors.begin(), actors.end(), [ selfLayoutId ]( const auto& entry ) {
          return entry.second.getLayoutId() == selfLayoutId && entry.second.getType() == TimelineActorType::BattleNpc;
        } );
        auto pSpawn = std::make_shared< TimepointDataBNpcSpawner >();
        const auto& count = data.at( "count" );
        const auto& maxCount = data.at( "maxCount" );
        if( ( selfLayoutId && owner == actors.end() ) || !actor.m_spawnTemplate || actor.getLayoutId() == selfLayoutId ||
            !count.is_number_integer() || !maxCount.is_number_integer() || count <= 0 || count > maxCount || maxCount > Common::MAX_DISPLAYED_ACTORS )
          throw std::invalid_argument( "Invalid BNpc spawner actors or limits" );
        pSpawn->m_layoutId = actor.getLayoutId();
        pSpawn->m_count = count.get< uint32_t >();
        pSpawn->m_maxCount = maxCount.get< uint32_t >();
        pSpawn->m_emitters = data.value( "emitters", std::vector< std::string >{} );
        pSpawn->m_offsets = data.value( "offsets", std::vector< std::vector< float > >{} );
        if( ( !pSpawn->m_emitters.empty() && pSpawn->m_emitters.size() != pSpawn->m_count ) ||
            ( !pSpawn->m_offsets.empty() && pSpawn->m_offsets.size() != pSpawn->m_maxCount ) )
          throw std::invalid_argument( "Expected one emitter per spawn and one offset per slot" );
        pSpawn->m_positions = data.value( "positions", std::vector< std::vector< float > >{} );
        if( data.contains( "spawnLayouts" ) )
        {
          const auto& layouts = data.at( "spawnLayouts" );
          if( !layouts.is_array() || layouts.size() != pSpawn->m_maxCount )
            throw std::invalid_argument( "Expected one spawn layout per slot" );
          for( const auto& layout : layouts )
          {
            if( !layout.is_number_integer() || layout <= 0 || layout > UINT32_MAX )
              throw std::invalid_argument( "Invalid spawn layout" );
            pSpawn->m_spawnLayouts.push_back( layout.get< uint32_t >() );
          }
        }
        if( !selfLayoutId )
        {
          if( !pSpawn->m_emitters.empty() || !pSpawn->m_offsets.empty() || pSpawn->m_positions.size() != pSpawn->m_maxCount )
            throw std::invalid_argument( "Director waves require one absolute position per slot" );
          for( const auto& point : pSpawn->m_positions )
            if( point.size() != 3 )
              throw std::invalid_argument( "Expected three spawn coordinates" );
        }
        else
        {
          if( !pSpawn->m_positions.empty() )
            throw std::invalid_argument( "Only director waves support absolute positions" );
          const auto& names = owner->second.getSubActorNames();
          for( const auto& emitter : pSpawn->m_emitters )
            if( std::find( names.begin(), names.end(), emitter ) == names.end() )
              throw std::invalid_argument( "Unknown spawner subactor " + emitter );
        }
        for( const auto& offset : pSpawn->m_offsets )
          if( offset.size() != 3 )
            throw std::invalid_argument( "Expected three spawn coordinates" );
        m_pData = pSpawn;
      }
      break;
      case TimepointDataType::SetEObjTimeline:
      {
        auto pStep = std::make_shared< TimepointDataEObjTimeline >( json.at( "data" ) );
        if( actors.at( pStep->m_target ).getType() != TimelineActorType::EventObject )
          throw std::invalid_argument( "Expected event object " + pStep->m_target );
        m_pData = pStep;
      }
      break;
      case TimepointDataType::TransitionObjects:
      {
        const auto& data = json.at( "data" );
        auto pStep = std::make_shared< TimepointDataTransitionObjects >();
        pStep->m_targets = data.at( "targets" ).get< std::vector< std::string > >();
        pStep->m_phase = data.at( "phase" ).get< std::string >();
        pStep->m_ifPhase = data.value( "ifPhase", std::string{} );
        pStep->m_countMessage = data.value( "countMessage", 0u );
        for( const auto& target : pStep->m_targets )
          if( actors.at( target ).getType() != TimelineActorType::EventObject || selfLayoutId == Common::INVALID_GAME_OBJECT_ID )
            throw std::invalid_argument( "Expected a BNpc to transition event objects" );
        m_pData = pStep;
      }
      break;
      case TimepointDataType::BNpcFlags:
      {
        auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "targetActor" ).get< std::string >();
        auto flags = dataJ.at( "flags" ).get< uint32_t >();
        auto flagsMaskJ = dataJ.at( "flagsMask" );
        auto flagsMask = 0xFFFFFFFF;
        auto invulnJ =  dataJ.at( "invulnType" );
        auto invincibilityType = Common::InvincibilityNone;

        if( !flagsMaskJ.is_null() )
          flagsMask = flagsMaskJ.get< uint32_t >();

        if( !invulnJ.is_null() )
          invincibilityType = invulnJ.get< Common::InvincibilityType >();

        // todo: hateSrc

        uint32_t layoutId = selfLayoutId;
        //if( auto it = actors.find( actorRef ); it != actors.end() )
        //  layoutId = it->second.m_layoutId;
        //else
        //  throw std::runtime_error( fmt::format( std::string( "Timepoint::from_json: BNpcFlags invalid actor ref: {}" ), actorRef ) );

        m_pData = std::make_shared< TimepointDataBNpcFlags >( layoutId, flags, flagsMask, invincibilityType );
      }
      break;

      case TimepointDataType::SetEObjState:
      {
        auto& dataJ = json.at( "data" );

        auto eobjName = dataJ.at( "eobjName" ).get< std::string >();
        auto state = dataJ.at( "state" ).get< uint32_t >();
        auto animation = dataJ.at( "animation" ).get< uint32_t >();
        auto permissionInvisibility = dataJ.at( "permissionInvisibility" ).get< uint32_t >();
        auto collision = dataJ.at( "collision" ).get< bool >();

        auto step = std::make_shared< TimepointDataEObjState >( eobjName, state, animation, permissionInvisibility, collision );
        if( dataJ.contains( "surface" ) )
        {
          step->m_surface = dataJ.at( "surface" ).get< std::string >();
          Common::Navi::parseSurface( step->m_surface );
        }
        m_pData = step;
      }
      break;
      case TimepointDataType::SetBgm:
      {
        auto& dataJ = json.at( "data" );
        auto bgmId = dataJ.at( "bgmId" ).get< uint32_t >();

        m_pData = std::make_shared< TimepointDataBGM >( bgmId );
      }
      break;
      case TimepointDataType::SetTrigger:
      {
        auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "targetActor" ).get< std::string >();
        auto phaseId = dataJ.at( "targetPhaseId" ).get< uint32_t >();
        auto triggerId = dataJ.at( "triggerId" ).get< uint32_t >();
        auto enabled = dataJ.at( "enabled" ).get< bool >();

        m_pData = std::make_shared< TimepointDataSetTrigger >( actorRef, phaseId, triggerId, enabled );
      }
      break;
      case TimepointDataType::Snapshot:
      {
        auto& dataJ = json.at( "data" );
        auto selectorName = dataJ.at( "selectorName" ).get< std::string >();
        auto actorRef = dataJ.at( "sourceActor" ).get< std::string >();
        auto excludeSelector = std::string(); // dataJ.at( "excludeSelectorName" ).get< std::string >();
        // todo: use exclude selector when added to ui

        m_pData = std::make_shared< TimepointDataSnapshot >( selectorName, actorRef, excludeSelector );
      }
      break;
      case TimepointDataType::InterruptAction:
      {
        auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "sourceActor" ).get< std::string >();
        auto actionId = dataJ.at( "actionId" ).get< uint32_t >();

        m_pData = std::make_shared< TimepointDataInterruptAction >( actorRef, actionId );
      }
      break;
      case TimepointDataType::RollRNG:
      {
        auto& dataJ = json.at( "data" );
        auto min = dataJ.at( "min" ).get< uint32_t >();
        auto max = dataJ.at( "max" ).get< uint32_t >();
        auto type = varTypeMap.at( dataJ.at( "type" ).get< std::string >() );
        auto idx = dataJ.at( "index" ).get< uint32_t >();

        m_pData = std::make_shared< TimepointDataRollRNG >( min, max, type, idx );
      }
      break;
      case TimepointDataType::Mechanic:
      {
        const auto& dataJ = json.at( "data" );
        auto instance = dataJ.at( "instance" ).get< std::string >();
        auto function = dataJ.at( "function" ).get< std::string >();
        auto args = dataJ.value( "args", nlohmann::json::object() );

        m_pData = std::make_shared< TimepointDataMechanic >( std::move( instance ), std::move( function ),
                                                             std::move( args ) );
      }
      break;
      case TimepointDataType::SetVar:
      {
        const auto& dataJ = json.at( "data" );
        auto type = varTypeMap.at( dataJ.at( "type" ).get< std::string >() );
        auto op = opMap.at( dataJ.at( "opc" ).get< std::string >() );
        auto idx = dataJ.at( "idx" ).get< uint64_t >();
        auto val = dataJ.at( "val" ).get< uint64_t >();

        m_pData = std::make_shared< TimepointDataSetVar >( type, op, idx, val );
      }
      break;
      case TimepointDataType::BubbleText:
      {
        const auto& dataJ = json.at( "data" );
        auto balloonId = dataJ.at( "balloonId" ).get< uint32_t >();
        auto talkerRef = dataJ.at( "talkerActorName" ).get< std::string >();
        auto params = dataJ.at( "params" ).get< std::vector< uint32_t > >();

        m_pData = std::make_shared< TimepointDataBubbleText >( balloonId, talkerRef, params );
      }
      break;
      case TimepointDataType::PathTo:
      {
        const auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "actorName" ).get< std::string >();
        auto pos = dataJ.at( "pos" ).get< std::vector< float > >();
        auto type = pathToTargetTypeMap.at( dataJ.at( "pathType" ).get< std::string >() );
        auto targetRef = dataJ.at( "targetActor" ).get< std::string >();
        auto selector = dataJ.at( "selectorName" ).get< std::string >();
        auto selectorIndex = dataJ.at( "selectorIndex" ).get< int32_t >();
        auto serverPath = dataJ.at( "serverPathId" ).get< uint32_t >();

        if( pos.size() < 3 )
          pos.resize( 3 );

        auto x = pos[ 0 ];
        auto y = pos[ 1 ];
        auto z = pos[ 2 ];

        bool useNavi = dataJ.at( "useNavi" ).get< bool >();

        m_pData = std::make_shared< TimepointDataPathTo >( type, actorRef, targetRef, selector, selectorIndex, x, y, z, serverPath, useNavi, dataJ.value( "ignoreObstacles", false ) );
      }
      break;
      case TimepointDataType::NpcYell:
      {
        auto& dataJ = json.at( "data" );
        auto actorRef = dataJ.at( "talkerActorName" ).get< std::string >();
        auto npcYellId = dataJ.at( "npcYellId" ).get< uint32_t >();
        auto params = dataJ.at( "params" ).get< std::vector< uint32_t > >();

        m_pData = std::make_shared< TimepointDataNpcYell >( actorRef, npcYellId, params );
      }
      break;
      default:
        break;
    }
  }

  bool Timepoint::execute( TimelineActor& self, TimelinePack& pack, EncounterPtr pEncounter, uint64_t time ) const
  {
    if( update( self, pack, pEncounter, time ) )
    {
      auto pTeri = pEncounter->getTeriPtr();
      const auto& players = pTeri->getPlayers();
      // send debug msg
      if( !m_description.empty() )
      {
        auto& playerMgr = Common::Service< Sapphire::World::Manager::PlayerMgr >::ref();

        for( const auto& player : players )
          playerMgr.sendDebug( *player.second, m_description );
      }

      return true;
    }
    return false;
  }

  bool Timepoint::update( TimelineActor& self, TimelinePack& pack, EncounterPtr pEncounter, uint64_t time ) const
  {
    auto pTeri = pEncounter->getTeriPtr();
    // todo: separate execute and update?
    switch( m_type )
    {
      case TimepointDataType::Idle:
      {
        // just wait up the duration of this timepoint
      }
      break;
      case TimepointDataType::Mechanic:
      {
        auto pMechanicData = std::dynamic_pointer_cast< TimepointDataMechanic, TimepointData >( m_pData );
        if( !pMechanicData )
          return false;

        pack.callMechanic( pMechanicData->m_instance, pMechanicData->m_function,
                           pMechanicData->m_args );
        return true;
      }
      break;
      case TimepointDataType::CastAction:
      {
        auto pActionData = std::dynamic_pointer_cast< TimepointDataAction, TimepointData >( m_pData );
        auto pBNpc = pack.getBNpcByRef( pActionData->m_sourceRef, pEncounter );
        if( !pBNpc )
          return false;
        if( !pBNpc->isAlive() )
          return true;

        auto pSubActor = pBNpc->getSubActor( pActionData->m_sourceRef );
        Common::Vector3 pos = pSubActor ? pSubActor->pos : pBNpc->getPos();
        uint32_t targetId = pBNpc->getId();
        switch( pActionData->m_targetType )
        {
          case ActionTargetType::None:
            targetId = Common::INVALID_GAME_OBJECT_ID;
            break;
          case ActionTargetType::Target:
            targetId = static_cast< uint32_t >( pBNpc->getTargetId() );
            break;
          case ActionTargetType::HighestEnmity:
          {
            auto pTarget = pBNpc->hateListGetHighest();
            if( !pTarget || !pTarget->isAlive() )
              return false;
            targetId = pTarget->getId();
          }
          break;
          case ActionTargetType::Self:
            targetId = pBNpc->getId();
            break;
          case ActionTargetType::SelectorPos:
          case ActionTargetType::SelectorTarget:
          {
            const auto& result = pack.getSnapshotResultAt( pActionData->m_selectorRef, pActionData->m_selectorIndex );

            if( result.m_entityId == Common::INVALID_GAME_OBJECT_ID )
              return true;
            targetId = result.m_entityId;
            pos = result.m_pos;
          }
          break;
          case ActionTargetType::FixedPos:
          {
            pos = { pActionData->m_posX, pActionData->m_posY, pActionData->m_posZ };
            targetId = pBNpc->getId();
          }
          break;
          case ActionTargetType::TimelineActor:
          {
            auto pActor = pack.getGameObjectByRef( pActionData->m_targetRef, pEncounter );
            if( pActor )
            {
              targetId = pActor->getId();
              pos = pActor->getPos();
            }
          }
          break;
          default:
            break;
        }
        auto& actionMgr = Common::Service< Sapphire::World::Manager::ActionMgr >::ref();
        if( pSubActor )
        {
          if( pActionData->m_targetType == ActionTargetType::Target )
          {
            auto pTarget = pBNpc->hateListGetHighest();
            if( !pTarget )
              return false;
            targetId = pTarget->getId();
            pos = pTarget->getPos();
          }
          return actionMgr.handleSubActorAction( *pBNpc, *pSubActor, pActionData->m_actionId, targetId, pos );
        }
        auto pAction = pBNpc->getCurrentAction();

        // todo: probably a flag on TimelinePack for PauseIfOutOfRange? idk
        // we need to pause the timeline if the player is out of range
        auto topHateId = pBNpc->getTargetId();
        {
          auto pTargetActor = pTeri->getEntityById( topHateId );
          if( !pTargetActor )
            pTargetActor = pBNpc->hateListGetHighest();

          if( pTargetActor )
          {
            if( auto pTargetChara = pTargetActor->getAsChara() )
            {
              if( targetId != pBNpc->getId() && pActionData->m_targetType != ActionTargetType::HighestEnmity )
              {
                // Retry this cast without freezing independent mechanics and other actors.
                if( !pBNpc->isFacingTarget( *pTargetChara, 0.99f ) )
                  return false;

                const auto distance = Common::Util::distance( pBNpc->getPos(), pTargetChara->getPos() );
                if( distance >= 3.f + pBNpc->getRadius() + pTargetChara->getRadius() )
                  return false;
              }
            }
          }
        }

        if( pAction || pBNpc->isFacingLocked() )
          return false;
        // A self-targeted cleave needs its facing locked before the cast
        // packet and the action filters snapshot the caster's rotation.
        if( pActionData->m_faceHighestEnmity )
        {
          auto pTarget = pBNpc->hateListGetHighest();
          if( !pTarget || !pTarget->isAlive() )
            return false;
          pBNpc->face( pTarget->getPos() );
          pBNpc->sendPositionUpdate( Common::Util::getTimeMs() );
        }
        if( pActionData->m_targetType == ActionTargetType::SelectorPos || pActionData->m_targetType == ActionTargetType::FixedPos )
          actionMgr.handlePlacedAction( *pBNpc, pActionData->m_actionId, pos, 0, targetId );
        else
          actionMgr.handleTargetedAction( *pBNpc, pActionData->m_actionId, targetId, 0, pActionData->m_fallbackPotency );
      }
      break;
      case TimepointDataType::SetPos:
      {
        auto pSetPosData = std::dynamic_pointer_cast< TimepointDataSetPos, TimepointData >( m_pData );
        auto pBNpc = pack.getBNpcByRef( pSetPosData->m_actorRef, pEncounter );
        auto pEObj = pEncounter->getEObjByName( pSetPosData->m_actorRef );

        Entity::GameObjectPtr pActorSelf = nullptr;
        if( pBNpc )
          pActorSelf = pBNpc;
        else if( pEObj )
          pActorSelf = pEObj;

        if( pActorSelf )
        {
          auto pSubActor = pBNpc ? pBNpc->getSubActor( pSetPosData->m_actorRef ) : nullptr;
          auto pos = pSubActor ? pSubActor->pos : pActorSelf->getPos();
          float rot = pSubActor ? pSubActor->rot : 0.f;
          switch( pSetPosData->m_targetType )
          {
            case SetPosTargetType::Target:
            {
              // todo: should eobj have targets?
              if( !pBNpc )
                break;

              auto inRange = pBNpc->getActionTargets();
              for( const auto& pActor : inRange )
              {
                if( pActor->getId() == pBNpc->getTargetId() )
                {
                  pos = pActor->getPos();
                  rot = pActor->getRot();
                  break;
                }
              }
            }
            break;
            case SetPosTargetType::SelectorPos:
            {
              const auto& result = pack.getSnapshotResultAt( pSetPosData->m_selectorName, pSetPosData->m_selectorIndex );
              if( result.m_entityId != Common::INVALID_GAME_OBJECT_ID )
              {
                pos = result.m_pos;
                rot = result.m_rot;
              }
            }
            break;
            // todo: idk what i was thinking here but should this just be the snapshotted position as above rather than live pos?
            case SetPosTargetType::SelectorTarget:
            {
              const auto& result = pack.getSnapshotResultAt( pSetPosData->m_selectorName, pSetPosData->m_selectorIndex );
              if( result.m_entityId != Common::INVALID_GAME_OBJECT_ID )
              {
                // find the target by id and copy their pos
                auto targetId = result.m_entityId;
                auto targets = pBNpc ? pBNpc->getActionTargets() : pActorSelf->getInRangeActors();
                for( const auto& pActor : targets )
                {
                  if( pActor->getId() == targetId )
                  {
                    pos = pActor->getPos();
                    rot = pActor->getRot();
                    break;
                  }
                }
              }
            }
            break;
            case SetPosTargetType::TimelineActor:
            {
              auto pActor = pack.getGameObjectByRef( pSetPosData->m_targetRef, pEncounter );
              if( pActor )
                pos = pActor->getPos();
            }
            break;
            default:
              break;
          }

          switch( pSetPosData->m_posType )
          {
            case SetPosType::Absolute:
            {
              if( pSetPosData->m_targetType != SetPosTargetType::SelectorPos && pSetPosData->m_targetType != SetPosTargetType::SelectorTarget )
              {
                pos = { pSetPosData->m_x, pSetPosData->m_y, pSetPosData->m_z };
                rot = pSetPosData->m_rot;
              }
            }
            break;
            case SetPosType::Relative:
            {
              auto offsetPos = Common::Util::getOffsettedPosition( pos, rot, pSetPosData->m_x, pSetPosData->m_y, pSetPosData->m_z );
              pos = offsetPos;
            }
            break;
            default:
              break;
          }

          if( pSubActor )
          {
            pSubActor->pos = pos;
            pSubActor->rot = rot;
            return true;
          }

          auto pNavi = pTeri->getNaviProvider();
          if( pBNpc )
          {
            // todo: handling agent should really be somewhere else
            if( pBNpc->getAgentId() != -1 )
            {
              if( pNavi )
                pBNpc->setAgentId( pNavi->updateAgentPosition( pBNpc->getAgentId(), pos, pBNpc->getRadius(), pNavi->getAgentSpeed( pBNpc->getAgentId() ) ) );
            }
            pBNpc->setRot( rot );
            pBNpc->setPos( pos, true );
          }
          else if( pEObj )
          {
            // todo: update navi with this eobj? eobj collision shapes are updated by setPos
            // but the eobj itself has no agent associated with it directly, only sub collision entries
            pEObj->setRot( rot );
            pEObj->setPos( pos, true );
          }
        }
      }
      break;

      case TimepointDataType::ActionTimeline:
      {
        auto pActionTimelineData = std::dynamic_pointer_cast< TimepointDataActionTimeLine, TimepointData >( m_pData );
        auto pBNpc = pack.getBNpcByRef( pActionTimelineData->m_actorRef, pEncounter );
        auto action = pActionTimelineData->m_actionId;

        if( pBNpc )
        {
          Network::Util::Packet::sendActorControl( pBNpc->getInRangePlayerIds(), pBNpc->getId(),
                                                   Network::ActorControl::PlayCharacterActionTimeline, action );
        }
      }
      break;
      case TimepointDataType::LogMessage:
      {
        auto pLogMessage = std::dynamic_pointer_cast< TimepointDataLogMessage, TimepointData >( m_pData );
        auto params = pLogMessage->m_params;

        // todo: probably should use ContentDirector

        {
          auto& playerMgr = Common::Service< Sapphire::World::Manager::PlayerMgr >::ref();
          for( auto& pPlayer : pEncounter->getPlayers() )
          {
            if( pPlayer )
              playerMgr.sendLogMessage( *pPlayer.get(), pLogMessage->m_messageId,
                                        params[ 0 ], params[ 1 ], params[ 2 ], params[ 3 ], params[ 4 ] );
          }
        }
      }
      break;
      case TimepointDataType::BattleTalk:
      {
        auto pTalk = std::static_pointer_cast< TimepointDataBattleTalk >( m_pData );
        auto pDirector = pEncounter->getDirector();
        auto pTalker = pack.getBNpcByRef( pTalk->m_talkerRef, pEncounter );
        if( !pDirector || ( !pTalk->m_talkerRef.empty() && !pTalker ) )
          break;

        const auto talkerId = pTalker ? pTalker->getId() : Common::INVALID_GAME_OBJECT_ID;
        for( const auto& [ id, pPlayer ] : pTeri->getPlayers() )
        {
          if( pPlayer )
            Manager::PlayerMgr::sendBattleTalk( *pPlayer, pTalk->m_battleTalkId, pDirector->getDirectorId(),
                                                pTalk->m_kind, pTalk->m_nameId, talkerId, pTalk->m_length, pTalk->m_params );
        }
      }
      break;
      case TimepointDataType::DirectorSeq:
      case TimepointDataType::DirectorVar:
      case TimepointDataType::DirectorVarLR:
      case TimepointDataType::DirectorFlags:
      {
        auto pDirectorData = std::dynamic_pointer_cast< TimepointDataDirector, TimepointData >( m_pData );

        uint32_t val = 0;
        uint32_t param = 0;

        // todo: this doesnt call the instance/quest battle script onDirector[Var/Seq/Flag]Change
        // todo: expand for fates
        Event::DirectorPtr pDirector = pEncounter->getDirector();

        // todo: this should never not be set?
        // todo: probably should use ContentDirector
        // todo: this needs to resend packets too
        if( pDirector )
        {
          switch( m_type )
          {
            case TimepointDataType::DirectorVar:
              val = pDirector->getDirectorVar( pDirectorData->m_data.index );
              param = pDirectorData->m_data.value.val;
              break;
            case TimepointDataType::DirectorFlags:
              val = pDirector->getFlags();
              param = pDirectorData->m_data.flags;
              break;
            case TimepointDataType::DirectorSeq:
              val = pDirector->getSequence();
              param = pDirectorData->m_data.seq;
              break;
            default:
              break;
          }

          switch( pDirectorData->m_directorOp )
          {
            case VarOpId::Set:
              val = param;
              break;
            case VarOpId::Add:
              val += param;
              break;
            case VarOpId::Sub:
              val -= param;
              break;
            case VarOpId::Mul:
              val *= param;
              break;
            case VarOpId::Div:
              val /= param;
              break;
            case VarOpId::Mod:
              val %= param;
              break;
            case VarOpId::Sll:
              val = val << param;
              break;
            case VarOpId::Srl:
              val = val >> param;
              break;
            case VarOpId::Or:
              val |= param;
              break;
            case VarOpId::Xor:
              val ^= param;
              break;
            case VarOpId::Nor:
              val = ~( val | param );
              break;
            case VarOpId::And:
              val &= param;
              break;
            default:
              break;
          }

          // if instance/quest battle, call director events in scripts
          auto pInstance = pTeri->getAsInstanceContent();
          auto pQuestBattle = pTeri->getAsQuestBattle();

          switch( m_type )
          {
            case TimepointDataType::DirectorVar:
            {
              if( pInstance )
                pInstance->setVar( pDirectorData->m_data.index, val );
              else if( pQuestBattle )
                pQuestBattle->setVar( pDirectorData->m_data.index, val );
              else
                pDirector->setDirectorVar( pDirectorData->m_data.index, val );
            }
            break;
            case TimepointDataType::DirectorFlags:
            {
              if( pInstance )
                pInstance->setFlags( val );
              else if( pQuestBattle )
                pQuestBattle->setFlags( val );
              else
                pDirector->setDirectorFlags( val );
            }
            break;
            case TimepointDataType::DirectorSeq:
            {
              if( pInstance )
                pInstance->setSequence( val );
              else if( pQuestBattle )
                pQuestBattle->setSequence( val );
              else
                pDirector->setDirectorSequence( val );
            }
            break;
            default:
              break;
          }

          // instance and quest battle resend vars on changing var/flag/seq, dont include them here
          if( !pInstance && !pQuestBattle )
            for( const auto& player : pTeri->getPlayers() )
              pDirector->sendDirectorVars( *player.second );
        }
      }
      break;
      case TimepointDataType::AddStatusEffect:
      {
        // todo:
      }
      break;
      case TimepointDataType::RemoveStatusEffect:
      {
      }
      break;
      case TimepointDataType::BNpcDespawn:
      {
        auto pDespawnData = std::dynamic_pointer_cast< TimepointDataBNpcDespawn, TimepointData >( m_pData );
        auto pBNpc = pEncounter->getBNpc( pDespawnData->m_layoutId );

        if( pBNpc )
        {
          pEncounter->removeBNpc( pDespawnData->m_layoutId );
          pTeri->removeActor( pBNpc );
        }
      }
      break;
      case TimepointDataType::BNpcSpawn:
      {
        auto pSpawnData = std::dynamic_pointer_cast< TimepointDataBNpcSpawn, TimepointData >( m_pData );
        std::optional< Entity::CharaPtr > initialTarget;
        if( pSpawnData->m_engageActor.empty() && !pSpawnData->m_hateSource.empty() )
          if( auto pSource = pack.getBNpcByRef( pSpawnData->m_hateSource, pEncounter ) )
            initialTarget = pSource->hateListGetHighest();
        auto pActor = pEncounter->spawnParticipant( pSpawnData->m_layoutId, pSpawnData->m_flags, pSpawnData->m_flagsMask,
                                                    pSpawnData->m_invincibilityType, nullptr, 0.f, initialTarget );
        if( pActor && !pSpawnData->m_engageActor.empty() )
          if( auto pTarget = pack.getBNpcByRef( pSpawnData->m_engageActor, pEncounter ); pTarget && pTarget->isAlive() )
          {
            // Direct boss spawns use the same low initial enmity as defense waves.
            if( pActor->getFateId() && pTeri->getFateMgr() && pTarget->getFateId() == pActor->getFateId() )
            {
              auto fate = pTeri->getFateMgr()->activeFate( pActor->getFateId() );
              if( fate && fate->defenseTotal )
                pActor->hateListAdd( pTarget, 1 );
            }
            pActor->aggro( pTarget );
            pTarget->aggro( pActor );
          }
      }
      break;
      case TimepointDataType::BNpcSpawner:
      {
        auto pOwner = pEncounter->getBNpc( self.getLayoutId() );
        if( self.getType() == TimelineActorType::Director || ( pOwner && pOwner->isAlive() ) )
          pEncounter->spawnWave( pOwner, *std::static_pointer_cast< TimepointDataBNpcSpawner >( m_pData ) );
      }
      break;
      case TimepointDataType::SetEObjTimeline:
      {
        auto pStep = std::static_pointer_cast< TimepointDataEObjTimeline >( m_pData );
        if( auto pObject = pEncounter->getEObjByName( pStep->m_target ) )
          pStep->apply( *pObject );
      }
      break;
      case TimepointDataType::TransitionObjects:
      {
        auto pStep = std::static_pointer_cast< TimepointDataTransitionObjects >( m_pData );
        uint32_t count = 0;
        for( const auto& target : pStep->m_targets )
        {
          if( !pStep->m_ifPhase.empty() && !pack.isPhaseActive( target, pStep->m_ifPhase ) )
            continue;
          pack.requestPhaseTransition( target, pStep->m_phase );
          ++count;
        }
        if( count && pStep->m_countMessage )
          for( const auto& pPlayer : pEncounter->getPlayersInside() )
            Common::Service< World::Manager::PlayerMgr >::ref().sendLogMessage( *pPlayer, pStep->m_countMessage, count );
      }
      break;
      case TimepointDataType::BNpcFlags:
      {
        auto pBNpcFlagData = std::dynamic_pointer_cast< TimepointDataBNpcFlags, TimepointData >( m_pData );
        auto pBNpc = pEncounter->getBNpc( pBNpcFlagData->m_layoutId );

        if( pBNpc )
        {
          auto flagsMask = pBNpcFlagData->m_flagsMask;
          auto currFlag = pBNpc->getFlags();
          auto flags = ( currFlag & ~flagsMask ) | ( pBNpcFlagData->m_flags & flagsMask );
          
          pBNpc->resetFlags( flags );
          pBNpc->setInvincibilityType( static_cast< Common::InvincibilityType >( pBNpcFlagData->m_invincibilityType ) );

          // todo: resend some bnpc packet/actrl?
        }
      }
      break;
      case TimepointDataType::SetEObjState:
      {
        auto pEObjData = std::dynamic_pointer_cast< TimepointDataEObjState, TimepointData >( m_pData );

        {
          auto pEObj = pEncounter->getEObjByName( pEObjData->m_eobjName );
          if( pEObj )
          {
            pEObj->setState( pEObjData->m_state );
            pEObj->setAnimation( pEObjData->m_animation );
            pEObj->setPermissionInvisibility( pEObjData->m_permissionInvisibility );
              if( !pEObjData->m_surface.empty() )
                pEObj->setCollisionSurface( Common::Navi::parseSurface( pEObjData->m_surface ) );
            pEObj->setCollisionEnabled( pEObjData->m_collision );
          }
        }
      }
      break;
      case TimepointDataType::SetBgm:
      {
        auto pBgmData = std::dynamic_pointer_cast< TimepointDataBGM, TimepointData >( m_pData );
        auto pInstance = pTeri->getAsInstanceContent();
        auto pQBattle = pTeri->getAsQuestBattle();

        // todo: quest battles refactor to inherit InstanceContent
        if( pInstance )
        {
          pInstance->setCurrentBGM( pBgmData->m_bgmId );
        }
        else if( pQBattle )
        {
          // todo:
        }
      }
      break;
      case TimepointDataType::SetTrigger:
      {
        auto pSetTriggerData = std::dynamic_pointer_cast< TimepointDataSetTrigger, TimepointData >( m_pData );

        pack.setTriggerEnabled( pSetTriggerData->m_actorRef, pSetTriggerData->m_phaseId, pSetTriggerData->m_triggerId, pSetTriggerData->m_enabled );
      }
      break;
      case TimepointDataType::Snapshot:
      {
        auto pSnapshotData = std::dynamic_pointer_cast< TimepointDataSnapshot, TimepointData >( m_pData );
        auto pBNpc = pack.getBNpcByRef( pSnapshotData->m_actorRef, pEncounter );

        if( pBNpc )
        {
          const auto& exclude = pack.getSnapshotTargetIds( pSnapshotData->m_excludeSelector );
          pack.createSnapshot( pSnapshotData->m_selector, *pBNpc, exclude );
        }
      }
      break;
      case TimepointDataType::InterruptAction:
      {
        auto pInterruptData = std::dynamic_pointer_cast< TimepointDataInterruptAction, TimepointData >( m_pData );
        auto pBNpc = pack.getBNpcByRef( pInterruptData->m_actorRef, pEncounter );

        if( pBNpc )
        {
          if( auto pSubActor = pBNpc->getSubActor( pInterruptData->m_actorRef ) )
          {
            if( pSubActor->pAction && pSubActor->pAction->getId() == pInterruptData->m_actionId )
              pSubActor->interrupt();
            return true;
          }
          auto pAction = pBNpc->getCurrentAction();
          if( pAction && pAction->getId() == pInterruptData->m_actionId )
          {
            pAction->setInterrupted( Common::ActionInterruptType::RegularInterrupt );
            pAction->interrupt();
          }
        }
      }
      break;
      case TimepointDataType::RollRNG:
      {
        auto pRNGData = std::dynamic_pointer_cast< TimepointDataRollRNG, TimepointData >( m_pData );

        auto& rngMgr = Common::Service< Common::Random::RNGMgr >::ref();
        auto val = rngMgr.getRandGenerator( pRNGData->m_min, pRNGData->m_max ).next();

        // if instance/quest battle, call director events in scripts
        auto pInstance = pTeri->getAsInstanceContent();
        auto pQuestBattle = pTeri->getAsQuestBattle();

        switch( pRNGData->m_type )
        {
          case VarType::Director:
          {
            auto pDirector = pEncounter->getDirector();

            if( pInstance )
              pInstance->setVar( pRNGData->m_idx, val );
            else if( pQuestBattle )
              pQuestBattle->setVar( pRNGData->m_idx, val );
            else if( pDirector )
              pDirector->setDirectorVar( pRNGData->m_idx, val );
          }
          break;
          case VarType::Custom:
          {
            auto pDirector = pEncounter->getDirector();

            if( pInstance )
              pInstance->setCustomVar( pRNGData->m_idx, val );
            else if( pQuestBattle )
              pQuestBattle->setCustomVar( pRNGData->m_idx, val );
            else if( pDirector )
              pDirector->setDirectorVar( pRNGData->m_idx, val );
          }
          break;
          case VarType::Pack:
          {
            pack.setVar( pRNGData->m_idx, val );
          }
          break;
        }
      }
      break;
      case TimepointDataType::SetVar:
      {
        auto pSetVarData = std::dynamic_pointer_cast< TimepointDataSetVar, TimepointData >( m_pData );

        auto type = pSetVarData->m_type;
        auto opc = pSetVarData->m_op;
        auto idx = pSetVarData->m_index;
        uint64_t val = 0;

        // if instance/quest battle, call director events in scripts
        auto pInstance = pTeri->getAsInstanceContent();
        auto pQuestBattle = pTeri->getAsQuestBattle();

        switch( type )
        {
          case VarType::Director:
          {
            auto pDirector = pEncounter->getDirector();
            if( pDirector )
              val = pDirector->getDirectorVar( idx );
          }
          break;
          case VarType::Custom:
          {
            auto pDirector = pEncounter->getDirector();
            if( pDirector )
              val = pDirector->getCustomVar( idx );
          }
          break;
          case VarType::Pack:
          {
            val = pack.getVar( idx );
          }
          break;
          default:
            break;
        }

        auto param = pSetVarData->m_val;

        switch( opc )
        {
          case VarOpId::Set:
            val = param;
            break;
          case VarOpId::Add:
            val += param;
            break;
          case VarOpId::Sub:
            val -= param;
            break;
          case VarOpId::Mul:
            val *= param;
            break;
          case VarOpId::Div:
            val /= param;
            break;
          case VarOpId::Mod:
            val %= param;
            break;
          case VarOpId::Sll:
            val = val << param;
            break;
          case VarOpId::Srl:
            val = val >> param;
            break;
          case VarOpId::Or:
            val |= param;
            break;
          case VarOpId::Xor:
            val ^= param;
            break;
          case VarOpId::Nor:
            val = ~( val | param );
            break;
          case VarOpId::And:
            val &= param;
            break;
          default:
            break;
        }

        auto pDirector = pEncounter->getDirector();

        switch( type )
        {
          case VarType::Director:
          {
            if( pInstance )
              pInstance->setVar( idx, val );
            else if( pQuestBattle )
              pQuestBattle->setVar( idx, val );
            else if( pDirector )
              pDirector->setDirectorVar( idx, val );
          }
          break;
          case VarType::Custom:
          {
            if( pInstance )
              pInstance->setCustomVar( idx, val );
            else if( pQuestBattle )
              pQuestBattle->setCustomVar( idx, val );
            else if( pDirector )
              pDirector->setDirectorVar( idx, val );
          }
          break;
          case VarType::Pack:
          {
            pack.setVar( idx, val );
          }
          break;
          default:
            break;
        }
      }
      break;
      case TimepointDataType::BubbleText:
      {
        auto pBubbleTextData = std::dynamic_pointer_cast< TimepointDataBubbleText, TimepointData >( m_pData );

        auto pActor = pack.getGameObjectByRef( pBubbleTextData->m_talkerRef, pEncounter );
        if( !pActor )
        {
          Logger::error( "Timepoint::execute: [BubbleText] Unable to find actor by name {}", pBubbleTextData->m_talkerRef );
          return false;
        }

        Network::Util::Packet::sendActorControl( pActor->getInRangePlayerIds(), pActor->getId(), Network::ActorControl::BubbleText,
                                                 pBubbleTextData->m_balloonId, pBubbleTextData->m_params[ 0 ], pBubbleTextData->m_params[ 1 ], pBubbleTextData->m_params[ 2 ]
        );
      }
      break;
      case TimepointDataType::PathTo:
      {
        auto pPathData = std::dynamic_pointer_cast< TimepointDataPathTo, TimepointData >( m_pData );

        // todo: do we want moving eobjs too?
        auto pActor = pack.getGameObjectByRef( pPathData->m_actorRef, pEncounter );
        if( !pActor )
        {
          Logger::error( "Timepoint::execute: [PathTo] Unable to find actor by name {}", pPathData->m_actorRef );
          return false;
        }

        uint32_t flags = World::AI::Controller::Controller::PathFlags::IgnoreActorCollision;
        if( !pPathData->m_useNavi )
          flags |= World::AI::Controller::Controller::PathFlags::IgnoreNavmesh;

        if( pPathData->m_ignoreObstacles )
          flags |= World::AI::Controller::Controller::PathFlags::IgnoreObstacles;

        Common::Vector3 pos{ pPathData->m_posX, pPathData->m_posY, pPathData->m_posZ };

        switch( pPathData->m_type )
        {
          case PathToTargetType::Target:
          {
            Entity::GameObjectPtr pTarget = nullptr;
            for( const auto& pIterActor : pActor->getInRangeActors() )
            {
              if( pIterActor->getId() == pActor->getTargetId() )
              {
                pTarget = pIterActor;
                pos = pTarget->getPos();
                break;
              }
            }
          }
          break;
          case PathToTargetType::SelectorPos:
          {
            const auto& result = pack.getSnapshotResultAt( pPathData->m_selector, pPathData->m_selectorIndex );
            if( result.m_entityId != Common::INVALID_GAME_OBJECT_ID )
            {
              pos = result.m_pos;
            }
          }
          break;
          // todo: idk what i was thinking here but should this just be the snapshotted position as above rather than live pos?
          case PathToTargetType::SelectorTarget:
          {
            const auto& result = pack.getSnapshotResultAt( pPathData->m_selector, pPathData->m_selectorIndex );
            if( result.m_entityId != Common::INVALID_GAME_OBJECT_ID )
            {
              auto targetId = result.m_entityId;
              for( const auto& pActor : pActor->getInRangeActors() )
              {
                if( pActor->getId() == targetId )
                {
                  pos = pActor->getPos();
                  break;
                }
              }
            }
          }
          break;
          case PathToTargetType::TimelineActor:
          {
            auto pTarget = pack.getGameObjectByRef( pPathData->m_targetRef, pEncounter );

            if( pTarget )
              pos = pTarget->getPos();
          }
          break;
          case PathToTargetType::FixedPos:
          {
            pos = { pPathData->m_posX, pPathData->m_posY, pPathData->m_posZ };
          }
          break;
          case PathToTargetType::ServerPath:
          {
            if( !pTeri )
              return false;

            auto pPath = pTeri->getServerPath( pPathData->m_serverPathId );
            if( !pPath || pPath->points.empty() )
              return false;

            auto controller = pActor->getController();
            if( !controller )
              return false;
            controller->followServerPath( pPathData->m_serverPathId, static_cast< AI::Controller::Controller::PathFlags >( flags ) );
            return controller->getPath().m_serverPathId == pPathData->m_serverPathId && controller->getPath().m_active;
          }
          default:
            break;
        }

        if( auto pController = pActor->getController() )
          pController->pathTo( pos, 0.1f, static_cast< AI::Controller::Controller::PathFlags >( flags ) );
      }
      break;
      case TimepointDataType::NpcYell:
      {
        auto pNpcYellData = std::dynamic_pointer_cast< TimepointDataNpcYell, TimepointData >( m_pData );

        auto pActor = pack.getGameObjectByRef( pNpcYellData->m_actorRef, pEncounter );
        if( !pActor )
        {
          Logger::error( "Timepoint::execute: [NpcYell] Unable to find actor by name {}", pNpcYellData->m_actorRef );
          return false;
        }

        // The recipient is the packet actor. The speaker and its BNpcName
        // are carried in the payload, even when the actor has no nameplate.
        for( auto characterId : pActor->getInRangePlayerIds( true ) )
        {
          auto player = Manager::playerMgr().findPlayer( characterId );
          if( !player )
            continue;
          auto pPacket = Network::Packets::makeZonePacket< Network::Packets::WorldPackets::Server::FFXIVIpcNpcYell >( player->getId() );
          auto& data = pPacket->data();
          data.ActorId = pActor->getId();
          data.NpcYellRowId = pNpcYellData->m_npcYellId;
          std::copy_n( pNpcYellData->m_params, 4, data.Params );
          if( pActor->isBattleNpc() )
            data.UnknownId = pActor->getAsBNpc()->getBNpcNameId();
          Manager::server().queueForPlayer( characterId, pPacket );
        }
      }
      break;
      default:
        break;
    }
    return true;
  }
}
