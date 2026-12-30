#include "Encounter.h"
#include <Navi/NavPolicy.h>
#include "Timepoint.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace Sapphire::World::Encounter
{
  EncounterDefinition EncounterDefinition::load( const std::string& path )
  {
    std::ifstream file( "data/encounterTimelines/" + path + ".json" );
    if( !file )
      throw std::runtime_error( "Missing encounter definition " + path );
    return parse( nlohmann::json::parse( file ), path );
  }

  EncounterDefinition EncounterDefinition::parse( const nlohmann::json& data, const std::string& path )
  {
    auto require = [ & ]( bool valid, const std::string& message ) {
      if( !valid )
        throw std::invalid_argument( path + " - " + message );
    };
    auto positive = [ & ]( const nlohmann::json& value ) {
      require( value.is_number_integer() && value > 0 && value <= UINT32_MAX, "Expected positive integer" );
      return value.get< uint32_t >();
    };
    auto point = [ & ]( const nlohmann::json& coords ) -> Common::Vector3 {
      require( coords.is_array() && coords.size() == 3, "Expected three coordinates" );
      return { coords.at( 0 ).get< float >(), coords.at( 1 ).get< float >(), coords.at( 2 ).get< float >() };
    };

    EncounterDefinition def{};
    def.version = positive( data.at( "version" ) );
    require( def.version == 31, "Expected encounter version 31" );
    def.key = data.at( "key" ).get< std::string >();
    require( !def.key.empty(), "Empty encounter key" );
    def.name = data.value( "name", def.key );
    def.timeline = path;
    const auto& arena = data.at( "arena" );
    def.ambient = data.at( "completion" ).at( "type" ) == "ambient";
    if( def.ambient )
      require( arena.at( "type" ) == "territory", "Ambient timelines must use a territory arena" );
    else if( arena.at( "type" ) == "polygon" )
    {
      def.shape = EncounterShape::POLYGON;
      def.shapeFileName = arena.at( "file" ).get< std::string >();
      require( !def.shapeFileName.empty(), "Missing polygon file" );
    }
    else if( arena.at( "type" ) == "cylinder" )
    {
      def.shape = EncounterShape::CYLINDER;
      def.position = point( arena.at( "center" ) );
      def.position2 = { arena.at( "radius" ).get< float >(), arena.at( "height" ).get< float >(), 0.f };
      require( def.position2.x > 0 && def.position2.y > 0, "Invalid cylinder" );
    }
    else
    {
      require( arena.at( "type" ) == "box", "Unknown arena type" );
      def.shape = EncounterShape::BOX;
      def.position = point( arena.at( "min" ) );
      def.position2 = point( arena.at( "max" ) );
      require( def.position.x < def.position2.x && def.position.y < def.position2.y && def.position.z < def.position2.z, "Invalid box" );
    }

    const auto& completion = data.at( "completion" );
    if( data.contains( "fate" ) )
    {
      const auto& fate = data.at( "fate" );
      require( arena.at( "type" ) == "cylinder" && ( completion.at( "type" ) == "defeatCount" || completion.at( "type" ) == "deliverItems" ),
               "Invalid FATE arena or objective" );
      require( positive( fate.at( "id" ) ) <= UINT16_MAX && positive( fate.at( "level" ) ) <= 60 &&
                       positive( fate.at( "syncLevel" ) ) >= fate.at( "level" ) && fate.at( "syncLevel" ) <= 60,
               "Invalid FATE id or level" );
      require( def.position2.x <= 655.35f && def.position2.y <= 655.35f, "FATE range exceeds packet limits" );
      for( const auto* key : { "exp", "gil", "seals" } )
      {
        const auto& amount = fate.at( key );
        require( amount.is_number_integer() && amount >= 0 && amount <= UINT32_MAX, "Invalid FATE reward" );
      }
      positive( fate.at( "rangeId" ) );
      auto& config = def.fate;
      config.id = fate.at( "id" ).get< uint16_t >();
      config.level = fate.at( "level" ).get< uint8_t >();
      config.syncLevel = fate.at( "syncLevel" ).get< uint8_t >();
      config.enabled = fate.value( "enabled", true );
      config.goal = positive( completion.at( "count" ) );
      config.duration = positive( fate.at( "duration" ) );
      config.cooldown = positive( fate.at( "cooldown" ) );
      config.exp = fate.at( "exp" ).get< uint32_t >();
      config.gil = fate.at( "gil" ).get< uint32_t >();
      config.seals = fate.at( "seals" ).get< uint32_t >();
      const auto& start = fate.at( "start" );
      if( start == "proximity" )
        config.start = FateStart::Proximity;
      else if( start == "interaction" )
        config.start = FateStart::Interaction;
      else
        require( start == "immediate", "Unknown FATE start condition" );
      require( fate.contains( "startLayout" ) == ( config.start != FateStart::Immediate ), "Invalid FATE starter" );
      if( fate.contains( "startLayout" ) )
        config.startLayout = positive( fate.at( "startLayout" ) );
      if( fate.contains( "introDialogue" ) || fate.contains( "activeDialogue" ) )
      {
        require( config.start == FateStart::Interaction && completion.at( "type" ) != "deliverItems",
                 "FATE dialogue requires an interaction starter outside collection" );
        if( fate.contains( "introDialogue" ) )
          config.introDialogue = positive( fate.at( "introDialogue" ) );
        if( fate.contains( "activeDialogue" ) )
        {
          require( config.introDialogue, "FATE active dialogue requires an introduction" );
          config.activeDialogue = positive( fate.at( "activeDialogue" ) );
        }
      }
      require( config.start != FateStart::Interaction || completion.at( "type" ) == "deliverItems" || config.introDialogue,
               "Non-collection interaction FATE requires an intro dialogue" );
      require( !completion.contains( "targetLayout" ) && !completion.contains( "protectLayout" ),
               "Declare defeat outcomes on actors and use trackHpLayout for health progress" );
    }
    else if( completion.at( "type" ) == "retreatBelowPercent" )
    {
      def.retreatBelowPercent = positive( completion.at( "percent" ) );
      require( def.retreatBelowPercent <= 100, "Invalid retreat threshold" );
    }
    else
      require( def.ambient || completion.at( "type" ) == "allRequiredDefeated", "Unknown completion type" );

    if( completion.contains( "retreatPhase" ) )
    {
      require( def.retreatBelowPercent != 0, "Retreat phase requires a retreat threshold" );
      def.retreatPhase = completion.at( "retreatPhase" ).get< std::string >();
      def.retreatDurationMs = positive( completion.at( "durationMs" ) );
    }
    def.linkParticipants = data.value( "linkParticipants", false );
    def.instanceOwned = data.value( "instanceOwned", false );
    def.waveSpawnFlags = data.value( "waveSpawnFlags", 0u );
    if( data.contains( "dutySupport" ) )
    {
      const auto& support = data.at( "dutySupport" );
      require( def.ambient && !def.fate.id && support.is_object() && !support.empty(), "Invalid duty support" );
      for( const auto& [ role, entry ] : support.items() )
      {
        const auto percent = [ & ]( const char* key, int min ) {
          if( !entry.contains( key ) )
            return 0;
          const auto& value = entry.at( key );
          require( value.is_number_integer() && value >= min && value <= 100, "Invalid duty support percentage" );
          return value.get< int32_t >();
        };
        DutySupport effect{ positive( entry.at( "statusId" ) ), percent( "damageDealt", 0 ),
                            percent( "damageTaken", -100 ), percent( "missingHpRegen", 0 ) };
        require( effect.statusId <= UINT16_MAX, "Invalid duty support status" );
        if( role == "tank" )
          def.dutySupport.emplace( Common::Role::Tank, effect );
        else if( role == "healer" )
          def.dutySupport.emplace( Common::Role::Healer, effect );
        else if( role == "damage" )
        {
          for( auto jobRole : { Common::Role::Melee, Common::Role::RangedPhysical, Common::Role::RangedMagical } )
            def.dutySupport.emplace( jobRole, effect );
        }
        else
          throw std::invalid_argument( path + " - Unknown duty support role " + role );
      }
    }

    if( data.contains( "combatProfiles" ) )
    {
      const auto& profiles = data.at( "combatProfiles" );
      require( profiles.is_array(), "Expected an array of combat profiles" );
      for( const auto& profile : profiles )
      {
        if( def.fate.id )
          require( profile.contains( "baseId" ) && profile.contains( "nameId" ) && profile.contains( "autoAttackId" ) &&
                   !profile.at( "autoAttackId" ).is_null() && !profile.contains( "roamingHp" ) && !profile.contains( "layoutId" ),
                   "FATE combat profiles require baseId, nameId and an auto attack and cannot set roamingHp or layoutId" );
        const auto nameId = positive( profile.at( "nameId" ) );
        const auto& attack = profile.at( "autoAttackId" );
        CombatProfile rule{ attack.is_null() ? 0u : positive( attack ), profile.value( "range", 3.f ) };
        if( profile.contains( "intervalMs" ) )
          rule.intervalMs = positive( profile.at( "intervalMs" ) );
        if( profile.contains( "roamingHp" ) )
          rule.roamingHp = positive( profile.at( "roamingHp" ) );
        require( rule.range > 0.f && rule.range <= 50.f, "Invalid combat range" );
        const auto baseId = profile.contains( "baseId" ) ? positive( profile.at( "baseId" ) ) : 0u;
        const auto layoutId = profile.contains( "layoutId" ) ? positive( profile.at( "layoutId" ) ) : 0u;
        require( !layoutId || baseId, "A layout combat profile requires a base ID" );
        require( def.combatProfiles.emplace( std::make_tuple( nameId, baseId, layoutId ), rule ).second, "Duplicate combat profile" );
      }
    }

    const auto actionKey = def.ambient || def.fate.id ? "ambientActions" : "actions";
    if( data.contains( actionKey ) )
    {
      require( data.at( actionKey ).is_array(), "Expected an action list" );
      for( const auto& action : data.at( actionKey ) )
      {
        EncounterAction rule{};
        if( action.contains( "baseId" ) )
          rule.baseId = positive( action.at( "baseId" ) );
        rule.cooldownMs = positive( action.at( "cooldownMs" ) );
        rule.range = action.at( "range" ).get< float >();
        rule.hpMax = action.value( "hpMax", 100u );
        rule.targetSelf = action.value( "targetSelf", false );
        const auto target = action.value( "target", "highestEnmity" );
        require( target == "highestEnmity" || target == "randomPlayer", "Unknown action target" );
        rule.randomPlayer = target == "randomPlayer";
        require( !rule.targetSelf || !action.contains( "target" ), "Conflicting action targets" );
        if( action.contains( "initialDelayMs" ) )
        {
          const auto& delay = action.at( "initialDelayMs" );
          require( delay.is_number_integer() && delay >= 0 && delay <= UINT32_MAX, "Invalid action delay" );
          rule.initialDelayMs = delay.get< uint32_t >();
        }
        if( action.contains( "rotation" ) )
        {
          const auto& rotation = action.at( "rotation" );
          require( rotation.is_array() && !rotation.empty() && !action.contains( "actionId" ) &&
                   !action.value( "once", false ), "Expected a repeating list of actions" );
          for( const auto& id : rotation )
            rule.rotation.push_back( positive( id ) );
        }
        else
          rule.rotation.push_back( positive( action.at( "actionId" ) ) );
        rule.hpMin = action.value( "hpMin", 0u );
        rule.once = action.value( "once", false );
        rule.selfDestruct = action.value( "selfDestruct", false );
        if( action.contains( "afterConsume" ) )
        {
          rule.afterConsume = positive( action.at( "afterConsume" ) );
          require( data.contains( "waves" ) && rule.rotation.size() == 1 && rule.randomPlayer &&
                   rule.initialDelayMs.has_value() && !rule.once, "Invalid consumption response" );
        }
        if( action.contains( "requiresPart" ) )
          rule.requiresPart = positive( action.at( "requiresPart" ) );
        if( action.contains( "afterWave" ) )
        {
          rule.afterWave = positive( action.at( "afterWave" ) );
          require( data.contains( "waves" ) && rule.afterWave <= data.at( "waves" ).size(), "Invalid action wave" );
        }
        if( action.contains( "untilWave" ) )
        {
          rule.untilWave = positive( action.at( "untilWave" ) );
          require( data.contains( "waves" ) && rule.untilWave <= data.at( "waves" ).size() &&
                   rule.afterWave < rule.untilWave, "Invalid action end wave" );
        }
        if( action.contains( "arenaRadius" ) )
        {
          rule.arenaRadius = action.at( "arenaRadius" ).get< float >();
          rule.takeoffAction = action.value( "takeoffAction", 0u );
          rule.landingAction = action.value( "landingAction", 0u );
          require( rule.once && !def.ambient && !def.fate.id && def.shape == EncounterShape::CYLINDER &&
                   rule.arenaRadius > 0 && rule.arenaRadius < def.position2.x, "Invalid arena transition" );
        }
        if( action.contains( "prisonLayout" ) )
        {
          rule.prisonLayout = positive( action.at( "prisonLayout" ) );
          const auto status = positive( action.at( "captiveStatus" ) );
          require( rule.randomPlayer && status <= UINT16_MAX && !def.ambient && !def.fate.id &&
                   std::any_of( data.at( "actors" ).begin(), data.at( "actors" ).end(), [&]( const auto& actor ) {
                     return actor.at( "layoutId" ) == rule.prisonLayout && actor.at( "completionRole" ) == "supporting" &&
                            actor.at( "binding" ).at( "activation" ) == "timeline";
                   } ), "Invalid prison action" );
          rule.captiveStatus = static_cast< uint16_t >( status );
        }
        require( rule.range > 0 && rule.hpMin <= rule.hpMax && rule.hpMax <= 100, "Invalid action range or HP threshold" );
        if( action.contains( "fallbackPotency" ) )
        {
          const auto potency = positive( action.at( "fallbackPotency" ) );
          require( potency <= UINT16_MAX, "Invalid action potency" );
          rule.fallbackPotency = static_cast< uint16_t >( potency );
        }
        if( action.contains( "party" ) )
        {
          const auto& party = action.at( "party" );
          const auto response = party.at( "response" ).get< std::string >();
          require( response == "stack" || response == "spread" || response == "cover", "Unknown party response" );
          if( response == "cover" )
            rule.party.response = PartyResponse::Cover;
          else
          {
            rule.party.response = response == "stack" ? PartyResponse::Stack : PartyResponse::Spread;
            rule.party.radius = party.at( "radius" ).get< float >();
            require( !rule.targetSelf && rule.party.radius > 0 && rule.party.radius <= 50.f,
                     "Party movement requires a target and a positive radius up to 50 yalms" );
          }
        }
        rule.npcSkill = action.value( "npcSkill", false );
        require( !rule.npcSkill || ( def.ambient && !def.fate.id && rule.baseId ), "Expected a scoped NPC skill" );
        if( action.contains( "afterAction" ) )
        {
          rule.afterAction = positive( action.at( "afterAction" ) );
          require( rule.npcSkill && rule.rotation.size() == 1 && rule.rotation.front() != rule.afterAction &&
                   rule.initialDelayMs.has_value(), "Expected an NPC follow-up with a delay" );
        }
        if( action.contains( "assistBases" ) )
        {
          const auto& bases = action.at( "assistBases" );
          require( rule.npcSkill && !rule.afterAction && rule.targetSelf && bases.is_array() && !bases.empty(),
                   "Expected a self-targeted NPC summon and assistant bases" );
          for( const auto& base : bases )
            rule.assistBases.push_back( positive( base ) );
        }
        // Support actions redirect ambient quest battle targets to nearby allies.
        if( action.contains( "support" ) )
        {
          const auto& support = action.at( "support" );
          require( def.ambient && !def.fate.id && support.is_object() && !rule.targetSelf &&
                   !action.contains( "target" ), "Invalid support action" );
          if( support.contains( "bases" ) )
          {
            const auto& bases = support.at( "bases" );
            require( bases.is_array(), "Expected a support bases array" );
            for( const auto& base : bases )
              rule.allyBases.push_back( positive( base ) );
          }
          if( support.contains( "player" ) )
          {
            const auto& player = support.at( "player" );
            require( player.is_boolean(), "Expected a boolean support player flag" );
            rule.includePlayer = player.get< bool >();
          }
          require( !rule.allyBases.empty() || rule.includePlayer, "Support requires a base or the player" );
          if( support.contains( "hpMax" ) )
          {
            const auto& hpMax = support.at( "hpMax" );
            require( hpMax.is_number_integer() && hpMax >= 1 && hpMax <= 100, "Invalid support HP threshold" );
            rule.allyHpMax = hpMax.get< uint32_t >();
          }
          if( support.contains( "skipStatus" ) )
          {
            const auto status = positive( support.at( "skipStatus" ) );
            require( status <= UINT16_MAX, "Invalid support skip status" );
            rule.skipStatus = static_cast< uint16_t >( status );
          }
        }
        auto& rules = def.actions[ positive( action.at( "nameId" ) ) ];
        for( const auto& previous : rules )
        {
          if( previous.party.response == rule.party.response && previous.party.radius == rule.party.radius )
            continue;
          for( auto id : rule.rotation )
            require( std::find( previous.rotation.begin(), previous.rotation.end(), id ) == previous.rotation.end(),
                     "Ambiguous party response for action" );
        }
        rules.push_back( rule );
      }
    }

    for( const auto& [ name, rules ] : def.actions )
    {
      for( const auto& rule : rules )
      {
        auto parent = rule.afterAction;
        for( size_t depth = 0; parent; ++depth )
        {
          const auto it = std::find_if( rules.begin(), rules.end(), [&]( const auto& candidate ) {
            return candidate.npcSkill && candidate.baseId == rule.baseId &&
                   std::find( candidate.rotation.begin(), candidate.rotation.end(), parent ) != candidate.rotation.end();
          } );
          require( it != rules.end() && depth < rules.size(), "Missing or cyclic NPC action prerequisite" );
          parent = it->afterAction;
        }
      }
    }
    def.placeName = data.value( "placeName", 0u );
    const auto& bgm = data.at( "bgm" );
    def.bgmInCombat = bgm.value( "combat", 0u );
    def.bgmToRestore = bgm.value( "restore", 0u );

    static const std::map< std::string, uint32_t > flags = {
            { "NoRoam", Entity::NoRoam },
            { "PassiveObject", Entity::PassiveObject },
            { "DeviceCharge", Entity::DeviceCharge },
            { "Untargetable", Entity::Untargetable },
            { "Invisible", Entity::Invisible },
            { "AutoAttackDisabled", Entity::AutoAttackDisabled },
            { "TurningDisabled", Entity::TurningDisabled },
            { "Immobile", Entity::Immobile },
            { "Invincible", Entity::Invincible },
            { "StayAlive", Entity::StayAlive },
            { "NoDeaggro", Entity::NoDeaggro } };
    std::set< std::string > names;
    std::set< uint32_t > layouts;
    auto readName = [ & ]( const nlohmann::json& item ) {
      auto name = item.at( "name" ).get< std::string >();
      require( !name.empty() && names.insert( name ).second, "Invalid or duplicate name " + name );
      return name;
    };
    auto checkPhases = [ & ]( const nlohmann::json& item ) {
      const auto& phases = item.at( "phases" );
      require( phases.is_array(), "Phases must be an array" );
      std::set< uint32_t > ids;
      for( const auto& phase : phases )
        require( ids.insert( positive( phase.at( "id" ) ) ).second, "Duplicate phase" );
      require( ids.empty() || ids.count( item.value( "initialPhaseId", 1u ) ), "Unknown initial phase" );
      auto checkTrigger = [ & ]( const nlohmann::json& trigger ) {
        const auto& action = trigger.at( "action" );
        if( action.at( "type" ) == "transitionPhase" )
          require( ids.count( positive( action.at( "phaseId" ) ) ), "Unknown phase transition" );
      };
      for( const auto& phase : phases )
        for( const auto& trigger : phase.at( "triggers" ) )
          checkTrigger( trigger );
      if( item.contains( "triggers" ) )
      {
        const auto& triggers = item.at( "triggers" );
        require( triggers.is_array() && ( triggers.empty() || !phases.empty() ), "Global triggers require a phase" );
        for( const auto& trigger : triggers )
          checkTrigger( trigger );
      }
    };
    bool required = false;
    require( data.at( "actors" ).is_array() && data.at( "eobjs" ).is_array(), "Expected actor and eobj lists" );
    for( const auto& actor : data.at( "actors" ) )
    {
      readName( actor );
      checkPhases( actor );
      const auto& binding = actor.at( "binding" );
      require( actor.at( "type" ) == "bnpc" && binding.at( "source" ) == "definition", "Invalid BNpc binding" );
      EncounterBNpc npc{};
      npc.type = actor.value( "friendly", false ) ? Common::BNpcType::Friendly : Common::BNpcType::Enemy;
      npc.layoutId = positive( actor.at( "layoutId" ) );
      npc.reserveLayout = binding.value( "reserveLayout", false );
      if( actor.contains( "level" ) )
      {
        require( def.fate.id && positive( actor.at( "level" ) ) <= 60, "Invalid FATE actor level" );
        npc.level = actor.at( "level" ).get< uint8_t >();
      }
      if( actor.contains( "baseId" ) || actor.contains( "nameId" ) )
      {
        const bool positioned = def.fate.id && npc.level && binding.contains( "position" );
        require( positioned || ( ( def.fate.id || data.contains( "waves" ) ) && binding.at( "activation" ) == "timeline" ),
                 "Only positioned FATE actors and wave templates may override a BNpc" );
        npc.baseId = positive( actor.at( "baseId" ) );
        npc.nameId = positive( actor.at( "nameId" ) );
      }
      require( layouts.insert( npc.layoutId ).second, "Duplicate actor layout" );
      if( binding.contains( "position" ) )
        def.spawnPositions.emplace( npc.layoutId, point( binding.at( "position" ) ) );
      if( !def.ambient || actor.at( "hp" ) != 0 )
        npc.hp = positive( actor.at( "hp" ) );
      if( actor.contains( "initialHp" ) )
      {
        npc.initialHp = positive( actor.at( "initialHp" ) );
        require( npc.initialHp <= npc.hp, "Initial HP exceeds actor maximum" );
      }
      if( actor.contains( "hpScaling" ) )
      {
        require( def.fate.id && npc.type == Common::BNpcType::Enemy, "HP scaling requires a FATE enemy" );
        const auto& scaling = actor.at( "hpScaling" );
        if( scaling.is_object() )
        {
          require( scaling.size() == 2 && scaling.contains( "curve" ) && scaling.contains( "baseHp" ),
                   "Expected a FATE HP curve and base HP" );
          npc.scalingBaseHp = positive( scaling.at( "baseHp" ) );
        }
        const auto& curve = scaling.is_object() ? scaling.at( "curve" ) : scaling;
        if( curve == "group" )
        {
          npc.hpScaling = FateHpScaling::Group;
        }
        else if( curve == "boss" )
        {
          npc.hpScaling = FateHpScaling::Boss;
        }
        else
        {
          require( curve == "bossAdd", "Invalid FATE HP scaling" );
          npc.hpScaling = FateHpScaling::BossAdd;
        }
      }
      npc.spawnEvent = binding.value( "spawnEvent", std::string{} );
      npc.despawnEvent = binding.value( "despawnEvent", std::string{} );
      npc.targetInstigator = binding.value( "targetInstigator", false );
      npc.timelineOnly = binding.at( "activation" ) == "timeline";
      // Waves, spawners and split fragments all inherit the definition's flags.
      if( npc.timelineOnly )
        npc.flags |= Entity::EncounterAdd;
      npc.remainOnSuccess = binding.value( "remainOnSuccess", false );
      npc.followsBoss = binding.value( "followsBoss", false );
      require( !npc.followsBoss || ( !def.retreatPhase.empty() && !npc.remainOnSuccess && !npc.timelineOnly &&
                                     actor.at( "completionRole" ) == "supporting" ),
               "Only an initial supporting actor can follow a retreating boss" );
      require( !npc.remainOnSuccess || ( !def.retreatPhase.empty() && actor.at( "completionRole" ) == "supporting" ),
               "Only supporting actors can remain after a retreat" );
      npc.combatAlly = actor.value( "combatAlly", false );
      require( !npc.combatAlly || ( def.fate.id && npc.type == Common::BNpcType::Friendly && !npc.timelineOnly ),
               "A FATE combat ally must be an initial friendly actor" );
      npc.priorityTarget = actor.value( "priorityTarget", false );
      require( !npc.priorityTarget || npc.type == Common::BNpcType::Enemy,
               "A priority target must be an enemy" );
      require( npc.timelineOnly || binding.at( "activation" ) == "initial", "Invalid activation" );
      require( npc.spawnEvent.empty() || npc.timelineOnly, "Event actors must start dormant" );
      if( actor.at( "completionRole" ) == "required" )
      {
        require( !npc.timelineOnly || data.contains( "waves" ), "A required participant must be active initially or in a wave" );
        if( !def.retreatPhase.empty() )
        {
          require( !required, "Retreat phase requires a single boss" );
          def.retreatActor = actor.at( "name" ).get< std::string >();
          const auto& phases = actor.at( "phases" );
          require( std::any_of( phases.begin(), phases.end(), [ & ]( const auto& phase ) {
                     return phase.at( "name" ) == def.retreatPhase;
                   } ),
                   "Unknown retreat phase" );
        }
        required = true;
        npc.completionRole = EncounterBNpcCompletionRole::Required;
      }
      else
        require( actor.at( "completionRole" ) == "supporting", "Invalid role" );
      for( const auto& flag : actor.value( "flags", std::vector< std::string >{} ) )
      {
        require( flags.count( flag ) != 0, "Unknown flag " + flag );
        npc.flags |= flags.at( flag );
      }
      const auto& children = actor.at( "subactors" );
      require( children.is_array() && children.size() <= Common::MAX_DISPLAYED_ACTORS - 2, "Invalid subactor list" );
      for( const auto& child : children )
      {
        require( child.is_object() && child.size() == 1, "Subactors only declare a name" );
        readName( child );
      }
      if( actor.contains( "onDefeat" ) )
      {
        const auto& steps = actor.at( "onDefeat" );
        require( def.fate.id && steps.is_array() && !steps.empty(), "Expected an immediate FATE defeat action list" );
        bool spawner = false;
        for( const auto& step : steps )
        {
          require( step.value( "startTime", 0u ) == 0, "Defeat actions must be immediate" );
          const auto& type = step.at( "type" );
          if( type == "bNpcSpawner" )
          {
            require( !spawner, "Duplicate defeat spawner" );
            spawner = true;
            continue;
          }

          auto& effect = npc.onDefeat;
          require( effect.type == FateDefeat::Type::None, "Conflicting FATE defeat outcomes" );
          if( type == "failFate" )
          {
            effect.type = FateDefeat::Type::Fail;
            continue;
          }

          effect.amount = positive( step.at( "data" ).at( "amount" ) );
          if( type == "advanceFate" )
          {
            require( completion.at( "type" ) == "defeatCount" && effect.amount <= def.fate.goal, "Invalid FATE progress action" );
            effect.type = FateDefeat::Type::Advance;
          }
          else
          {
            require( type == "grantFateItem" && completion.at( "type" ) == "deliverItems" && effect.amount <= UINT8_MAX,
                     "Expected a collection item grant" );
            effect.type = FateDefeat::Type::GrantItem;
          }
        }
      }
      def.participants.emplace_back( npc );
    }
    require( required != ( def.ambient || def.fate.id ), "Only boss encounters must have a required participant" );
    if( data.contains( "waves" ) )
    {
      const auto& waves = data.at( "waves" );
      require( required && def.retreatPhase.empty() && waves.is_array() && !waves.empty(), "Invalid encounter waves" );
      std::set< uint32_t > initial, pending, used, tetherLayouts, supporting;
      for( const auto& npc : def.participants )
        if( npc.completionRole == EncounterBNpcCompletionRole::Required )
          ( npc.timelineOnly ? pending : initial ).insert( npc.layoutId );
        else if( npc.timelineOnly && npc.type == Common::BNpcType::Enemy && npc.spawnEvent.empty() )
          supporting.insert( npc.layoutId );
      require( !initial.empty(), "A wave needs an initial participant" );
      for( const auto& entry : waves )
      {
        EncounterWave wave;
        wave.source = entry.value( "source", 0u );
        wave.hpMax = entry.value( "hpMax", 100u );
        wave.protectors = entry.value( "protectors", std::vector< uint32_t >{} );
        wave.tetherProtectors = entry.value( "tetherProtectors", false );
        wave.holdSource = entry.value( "holdSource", false );
        if( entry.contains( "staggerMs" ) )
        {
          wave.staggerMs = positive( entry.at( "staggerMs" ) );
          require( !wave.protectors.empty(), "Stagger requires a shield phase" );
        }
        if( entry.contains( "takeoffAction" ) || entry.contains( "landingAction" ) )
        {
          require( wave.staggerMs && wave.source && !def.actions.empty() && def.shape == EncounterShape::CYLINDER,
                   "A jump on shield break needs a boss, downtime and a circular arena" );
          wave.takeoffAction = positive( entry.at( "takeoffAction" ) );
          wave.landingAction = positive( entry.at( "landingAction" ) );
        }
        wave.device = entry.value( "device", std::string{} );
        wave.switches = entry.value( "switches", std::vector< std::string >{} );
        require( wave.switches.empty() || wave.holdSource, "Switches require a mandatory phase" );
        require( !wave.holdSource || ( wave.source && wave.device.empty() && !wave.protectors.empty() ),
                 "A mandatory phase needs a boss and protectors" );
        require( !wave.tetherProtectors || !wave.protectors.empty(), "Tethers require wave protectors" );
        wave.spawnAtSource = entry.value( "spawnAtSource", false );
        wave.exposePart = entry.value( "exposePart", false );
        require( !wave.exposePart || ( wave.source && wave.spawnAtSource ),
                 "An exposed part must spawn at its boss" );
        wave.regeneratePart = entry.value( "regeneratePart", false );
        require( !wave.regeneratePart || ( wave.exposePart && wave.staggerMs && !wave.takeoffAction &&
                 !wave.tetherProtectors && !wave.holdSource && wave.hpMax == 100 && waves.size() == 1 &&
                 entry.at( "actors" ).size() == 1 && wave.protectors.size() == 1 ),
                 "A regenerating part needs one shield at full health and a recovery time" );
        if( entry.contains( "deadlineMs" ) )
          wave.deadlineMs = positive( entry.at( "deadlineMs" ) );
        if( entry.contains( "captiveStatus" ) )
        {
          wave.captiveStatus = positive( entry.at( "captiveStatus" ) );
          require( !wave.spawnAtSource && entry.at( "actors" ).size() == 1 && wave.captiveStatus <= UINT16_MAX,
                   "A restraint needs one actor at its victim" );
        }
        require( !( wave.spawnAtSource || wave.deadlineMs || wave.captiveStatus ) || ( wave.source && wave.device.empty() ),
                 "Wave mechanics need a source and cannot use a device" );
        require( wave.hpMax > 0 && wave.hpMax <= 100, "Invalid wave threshold" );
        require( wave.source ? initial.count( wave.source ) != 0 : wave.protectors.empty() && wave.device.empty(), "Invalid wave source" );
        require( entry.at( "actors" ).is_array() && !entry.at( "actors" ).empty(), "Empty wave" );
        std::set< uint32_t > unique;
        for( const auto& actor : entry.at( "actors" ) )
        {
          auto id = positive( actor );
          // A tether wave cannot advance until its protectors die. Galvanth
          // summons a fresh imp at the same layout in each of his three waves.
          const bool tether = wave.tetherProtectors &&
                              std::find( wave.protectors.begin(), wave.protectors.end(), id ) != wave.protectors.end();
          // Ordinary boss reinforcements can survive the boss. Never use a
          // supporting actor as a mandatory objective, tether or device.
          const bool optional = supporting.count( id ) && wave.source && wave.protectors.empty() &&
                                wave.device.empty() && !wave.deadlineMs && !wave.captiveStatus && !entry.contains( "consumeAction" );
          // A clear-triggered wave cannot overlap its predecessors. It can reuse
          // a defeated layout (the sifter and flambeau groups in Copperbell).
          const bool reuse = entry.value( "reuseDefeated", false );
          const bool cleared = !wave.source && reuse;
          // A single required add blocks the next HP wave until it dies.
          // Qarn reuses the same Verge layout for consecutive solo summons.
          const bool repeat = reuse && wave.source && pending.count( id ) && !def.waves.empty() &&
                              def.waves.back().source == wave.source && def.waves.back().layouts.size() == 1 &&
                              def.waves.back().layouts.front() == id && def.waves.back().protectors.empty() &&
                              def.waves.back().device.empty() && !def.waves.back().consumeAction;
          require( unique.insert( id ).second && ( pending.count( id ) || optional || ( cleared && initial.count( id ) ) ) &&
                   ( used.insert( id ).second || cleared || repeat || !wave.device.empty() || ( tether && tetherLayouts.count( id ) ) ),
                   "Invalid wave participant" );
          if( tether )
            tetherLayouts.insert( id );
          for( const auto& npc : def.participants )
            if( npc.layoutId == id && npc.baseId )
              require( wave.spawnAtSource, "A wave template must spawn at its source" );
          wave.layouts.push_back( id );
        }
        if( entry.contains( "consumeAction" ) )
        {
          wave.consumeAction = positive( entry.at( "consumeAction" ) );
          wave.consumeDelayMs = positive( entry.at( "consumeDelayMs" ) );
          require( wave.source && wave.device.empty() && wave.protectors.empty(), "Invalid consumption wave" );
        }
        for( auto id : wave.protectors )
          require( unique.count( id ) != 0, "A protector must be part of this wave" );
        if( !wave.device.empty() )
        {
          wave.fuseMs = positive( entry.at( "fuseMs" ) );
          if( entry.contains( "detonationAction" ) )
          {
            wave.detonationAction = positive( entry.at( "detonationAction" ) );
            const auto potency = positive( entry.at( "detonationPotency" ) );
            require( potency <= UINT16_MAX, "Invalid detonation potency" );
            wave.detonationPotency = static_cast< uint16_t >( potency );
          }
          wave.radius = entry.at( "radius" ).get< float >();
          require( wave.radius > 0 && wave.protectors.empty(), "Invalid detonation" );
          const auto& fragments = entry.at( "fragments" );
          wave.fragmentLayout = positive( fragments.at( "layout" ) );
          wave.fragmentCount = positive( fragments.at( "count" ) );
          require( pending.count( wave.fragmentLayout ) && used.insert( wave.fragmentLayout ).second && wave.fragmentCount <= 32,
                   "Invalid fragment template" );
          require( def.waves.empty() || ( def.waves.front().source == wave.source && def.waves.front().device == wave.device ),
                   "Device stages must use the same source and switch" );
        }
        def.waves.push_back( std::move( wave ) );
      }
      for( auto layout : pending )
        require( used.count( layout ), "Unreachable required participant" );
    }
    for( const auto& [ name, actions ] : def.actions )
      for( const auto& action : actions )
        if( action.requiresPart )
          require( std::any_of( def.waves.begin(), def.waves.end(), [&]( const auto& wave ) {
            const auto& parts = wave.protectors.empty() ? wave.layouts : wave.protectors;
            return wave.exposePart && std::find( parts.begin(), parts.end(), action.requiresPart ) != parts.end();
          } ), "Action requires an unknown attached part" );
    if( def.fate.id )
    {
      require( !layouts.empty() && data.contains( "director" ), "Expected FATE participants and a director" );
      auto& config = def.fate;
      if( config.startLayout )
      {
        require( std::any_of( def.participants.begin(), def.participants.end(), [ & ]( const auto& npc ) {
          return npc.layoutId == config.startLayout && !npc.timelineOnly && npc.type == Common::BNpcType::Friendly;
        } ), "FATE starter must be an initial friendly actor" );
      }
      require( !completion.contains( "escortDestination" ), "Escort requires escortPathId" );
      if( completion.contains( "escortPathId" ) )
      {
        const bool interaction = config.start == FateStart::Interaction && config.introDialogue;
        require( completion.at( "type" ) == "defeatCount" && !completion.contains( "trackHpLayout" ) &&
                 ( config.start == FateStart::Proximity || interaction ) && config.goal > 1, "Invalid escort objective" );
        require( std::any_of( def.participants.begin(), def.participants.end(), [ & ]( const auto& npc ) {
          return npc.layoutId == config.startLayout && npc.onDefeat.type == FateDefeat::Type::Fail &&
                 !( npc.flags & Entity::Immobile );
        } ), "Escort starter must be mobile and fail on defeat" );
        require( def.spawnPositions.count( config.startLayout ), "Missing escort start" );
        config.escortPathId = positive( completion.at( "escortPathId" ) );
      }
      if( completion.at( "type" ) == "deliverItems" )
      {
        require( config.startLayout && !completion.contains( "trackHpLayout" ), "Collection FATEs require a friendly recipient" );
        auto& collection = config.collection.emplace();
        collection.item = positive( completion.at( "item" ) );
        collection.object = positive( completion.at( "object" ) );
        collection.graceSeconds = positive( completion.at( "graceSeconds" ) );
        const auto& dialogue = completion.at( "dialogue" );
        collection.intro = positive( dialogue.at( "intro" ) );
        collection.request = positive( dialogue.at( "request" ) );
        collection.empty = positive( dialogue.at( "empty" ) );
        collection.extra = positive( dialogue.at( "extra" ) );
        collection.complete = positive( dialogue.at( "complete" ) );
        const auto& nodes = completion.at( "nodes" );
        if( completion.contains( "reuseSeconds" ) )
          collection.reuseSeconds = positive( completion.at( "reuseSeconds" ) );
        require( nodes.is_array() && ( collection.reuseSeconds ? nodes.size() == 1 :
                                       nodes.size() > FateCollectionDefinition::HistorySize ),
                 "Provide a timed single pickup or enough collection nodes to allow reuse" );
        for( const auto& node : nodes )
        {
          const auto layout = positive( node.at( "layoutId" ) );
          require( layouts.insert( layout ).second, "Duplicate collection layout" );
          const auto pos = point( node.at( "position" ) );
          collection.positions.emplace( layout, pos );
          require( std::hypot( pos.x - def.position.x, pos.z - def.position.z ) <= def.position2.x &&
                   std::abs( pos.y - def.position.y ) <= def.position2.y, "Collection point outside FATE" );
        }
      }
      else
      {
        require( std::any_of( def.participants.begin(), def.participants.end(), []( const auto& npc ) {
          return npc.onDefeat.type == FateDefeat::Type::Advance;
        } ), "FATE has no progress source" );
        if( completion.contains( "trackHpLayout" ) )
        {
          config.trackHpLayout = positive( completion.at( "trackHpLayout" ) );
          require( config.goal == 1 && std::any_of( def.participants.begin(), def.participants.end(), [ & ]( const auto& npc ) {
            return npc.layoutId == config.trackHpLayout && npc.onDefeat.type == FateDefeat::Type::Advance;
          } ), "FATE health progress requires a single defeat objective" );
        }
      }
    }
    if( data.contains( "director" ) )
    {
      require( def.fate.id || def.ambient, "A director requires a FATE or territory timeline" );
      readName( data.at( "director" ) );
      checkPhases( data.at( "director" ) );
    }

    std::set< std::string > objects;
    for( const auto& object : data.at( "eobjs" ) )
    {
      auto name = readName( object );
      checkPhases( object );
      const auto& binding = object.at( "binding" );
      auto instanceName = binding.at( "name" ).get< std::string >();
      require( binding.at( "source" ) == "instance" && !instanceName.empty() && objects.insert( instanceName ).second,
               "Invalid instance binding for " + name );
      def.objectBindings.emplace( name, instanceName );
    }
    const auto& lockout = data.at( "lockout" );
    def.hasLockout = lockout.at( "enabled" ).get< bool >();
    def.useEnemySkills = data.value( "useEnemySkills", false );
    require( !def.useEnemySkills || ( !def.hasLockout && !def.ambient && !def.fate.id &&
             completion.at( "type" ) == "allRequiredDefeated" ), "Only unsealed packs can inherit enemy skills" );
    def.preserveDefeated = completion.value( "preserveDefeated", false );
    require( !def.preserveDefeated || ( def.useEnemySkills && !def.linkParticipants && !def.hasLockout &&
             completion.at( "type" ) == "allRequiredDefeated" && def.waves.empty() ),
             "Only unlinked unsealed enemy skill packs without waves can preserve defeated actors" );
    require( !( def.ambient || def.fate.id ) || !def.hasLockout, "Ambient timelines cannot seal the territory" );
    require( lockout.at( "delayMs" ).is_number_integer() && lockout.at( "delayMs" ) >= 0, "Invalid lockout delay" );
    def.lockoutDelayMs = lockout.at( "delayMs" ).get< uint64_t >();
    std::set< std::string > doors;
    for( const auto& side : { "entrances", "exits" } )
      for( const auto& alias : lockout.at( side ).get< std::vector< std::string > >() )
      {
        require( def.objectBindings.count( alias ) && doors.insert( alias ).second, "Invalid lockout object " + alias );
        def.lockoutObjects[ side ].emplace_back( alias );
      }

    def.lifecycle = data.at( "lifecycle" );
    require( def.lifecycle.is_object(), "Invalid lifecycle" );
    for( const auto& [ event, steps ] : def.lifecycle.items() )
    {
      require( ( event == "onActivate" || event == "onReset" || event == "onSuccess" ) && steps.is_array(), "Invalid lifecycle hook " + event );
      std::set< uint32_t > ids;
      for( const auto& step : steps )
      {
        const auto& args = step.at( "data" );
        require( ids.insert( positive( step.at( "id" ) ) ).second && step.at( "startTime" ) == 0, "Lifecycle steps must be unique and immediate" );
        require( def.objectBindings.count( args.at( "target" ).get< std::string >() ), "Unknown lifecycle target" );
        require( step.at( "type" ) == "setEObjTimeline" || step.at( "type" ) == "setEObjState", "Invalid lifecycle action" );
        if( args.contains( "collision" ) )
          require( step.at( "type" ) == "setEObjState" && args.at( "collision" ).is_boolean(), "Invalid object collision" );
        if( args.contains( "surface" ) )
        {
          require( args.contains( "collision" ), "Surface requires an explicit collision state" );
          Common::Navi::parseSurface( args.at( "surface" ).get< std::string >() );
        }
        if( args.contains( "permissionInvisibility" ) )
        {
          const auto& permission = args.at( "permissionInvisibility" );
          require( step.at( "type" ) == "setEObjState" && permission.is_number_integer() && permission >= 0 && permission <= 7,
                   "Invalid object visibility" );
        }
        if( step.at( "type" ) == "setEObjTimeline" )
          TimepointDataEObjTimeline{ args };
        else
        {
          const auto& value = args.at( "state" );
          require( value.is_number_integer() && value >= 0 && value <= 255, "Invalid lifecycle state" );
        }
      }
    }
    return def;
  }
}// namespace Sapphire::World::Encounter
