#include <algorithm>
#include <cmath>

#include <Exd/ExdData.h>
#include <Common.h>
#include <Logging/Logger.h>
#include <Service.h>

#include "Actor/Chara.h"
#include "Action/CommonAction.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Util/UtilMath.h"

#include "Inventory/Item.h"
#include "StatusEffect/StatusEffect.h"

#include "CalcStats.h"

#include "Manager/PlayerMgr.h"

using namespace Sapphire::Math;
using namespace Sapphire::Entity;
using namespace Sapphire::World::Manager;

const int levelTable[61][6] =
{
  // MAIN,SUB,DIV,HP,ELMT,THREAT
  { 1, 1, 1, 1, 1, 1 },
  { 20, 56, 56, 86, 52, 2 },
  { 21, 57, 57, 101, 54, 2 },
  { 22, 60, 60, 109, 56, 3 },
  { 24, 62, 62, 116, 58, 3 },
  { 26, 65, 65, 123, 60, 3 },
  { 27, 68, 68, 131, 62, 3 },
  { 29, 70, 70, 138, 64, 4 },
  { 31, 73, 73, 145, 66, 4 },
  { 33, 76, 76, 153, 68, 4 },
  { 35, 78, 78, 160, 70, 5 },
  { 36, 82, 82, 174, 73, 5 },
  { 38, 85, 85, 188, 75, 5 },
  { 41, 89, 89, 202, 78, 6 },
  { 44, 93, 93, 216, 81, 6 },
  { 46, 96, 96, 230, 84, 7 },
  { 49, 100, 100, 244, 86, 7 },
  { 52, 104, 104, 258, 89, 8 },
  { 54, 109, 109, 272, 93, 9 },
  { 57, 113, 113, 286, 95, 9 },
  { 60, 116, 116, 300, 98, 10 },
  { 63, 122, 122, 333, 102, 10 },
  { 67, 127, 127, 366, 105, 11 },
  { 71, 133, 133, 399, 109, 12 },
  { 74, 138, 138, 432, 113, 13 },
  { 78, 144, 144, 465, 117, 14 },
  { 81, 150, 150, 498, 121, 15 },
  { 85, 155, 155, 531, 125, 16 },
  { 89, 162, 162, 564, 129, 17 },
  { 92, 168, 168, 597, 133, 18 },
  { 97, 173, 173, 630, 137, 19 },
  { 101, 181, 181, 669, 143, 20 },
  { 106, 188, 188, 708, 148, 22 },
  { 110, 194, 194, 747, 153, 23 },
  { 115, 202, 202, 786, 159, 25 },
  { 119, 209, 209, 825, 165, 27 },
  { 124, 215, 215, 864, 170, 29 },
  { 128, 223, 223, 903, 176, 31 },
  { 134, 229, 229, 942, 181, 33 },
  { 139, 236, 236, 981, 186, 35 },
  { 144, 244, 244, 1020, 192, 38 },
  { 150, 253, 253, 1088, 200, 40 },
  { 155, 263, 263, 1156, 207, 43 },
  { 161, 272, 272, 1224, 215, 46 },
  { 166, 283, 283, 1292, 223, 49 },
  { 171, 292, 292, 1360, 231, 52 },
  { 177, 302, 302, 1428, 238, 55 },
  { 183, 311, 311, 1496, 246, 58 },
  { 189, 322, 322, 1564, 254, 62 },
  { 196, 331, 331, 1632, 261, 66 },
  { 202, 341, 341, 1700, 269, 70 },
  { 204, 342, 393, 1774, 270, 84 },
  { 205, 344, 444, 1851, 271, 99 },
  { 207, 345, 496, 1931, 273, 113 },
  { 209, 346, 548, 2015, 274, 128 },
  { 210, 347, 600, 2102, 275, 142 },
  { 212, 349, 651, 2194, 276, 157 },
  { 214, 350, 703, 2289, 278, 171 },
  { 215, 351, 755, 2388, 279, 186 },
  { 217, 352, 806, 2492, 280, 200 },
  { 218, 354, 858, 2600, 282, 215 },
};

std::unique_ptr< Sapphire::Common::Random::RandGenerator< float > > CalcStats::rnd = nullptr;

/*
   Class used for battle-related formulas and calculations.
   Big thanks to the Theoryjerks group!

   NOTE:
   Formulas here shouldn't be considered final. It's possible that the formula it was based on is correct but
   wasn't implemented correctly here, or approximated things due to limited knowledge of how things work in retail.
   It's also possible that we're using formulas that were correct for previous patches, but not the current version.

   TODO:

   Base HP val modifier. I can only find values for levels 50~70.
   Dereferencing the actor (Player right now) for stats seem meh, perhaps consider a structure purely for stats?
   Reduce repeated code (more specifically the data we pull from exd)
*/

// 3 Versions. SB and HW are linear, ARR is polynomial.
// Originally from Player.cpp, calculateStats().

float CalcStats::calculateBaseStat( const Chara& chara )
{
  float base = 0.0f;
  uint8_t level = chara.getEffectiveLevel();

  if( level > Common::MAX_PLAYER_LEVEL )
    level = Common::MAX_PLAYER_LEVEL;

  return static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::MAIN ] );
}

// Leggerless' HP Formula
// ROUNDDOWN(JobModHP * (BaseHP / 100)) + ROUNDDOWN(VitHPMod / 100 * (VIT - BaseDET))

uint32_t CalcStats::calculateMaxHp( Entity::Player& player )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  // TODO: Replace ApproxBaseHP with something that can get us an accurate BaseHP.
  // Is there any way to pull reliable BaseHP without having to manually use a pet for every level, and using the values from a table?
  // More info here: https://docs.google.com/spreadsheets/d/1de06KGT0cNRUvyiXNmjNgcNvzBCCQku7jte5QxEQRbs/edit?usp=sharing

  auto classInfo = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( player.getClass() ) );
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( player.getEffectiveLevel() );

  if( !classInfo || !paramGrowthInfo )
    return 0;

  uint8_t level = player.getEffectiveLevel();

  float baseStat = calculateBaseStat( player );
  auto vitStat = player.getStatValue( Common::BaseParam::Vitality );
  uint16_t hpMod = paramGrowthInfo->data().ParamBase;
  uint16_t jobModHp = classInfo->data().Hp;
  float approxBaseHp = 0.0f; // Read above
  float hpModPercent = player.getModifier( Common::ParamModifier::HPPercent );

  approxBaseHp = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::HP ] );

  auto result = static_cast< uint32_t >( floor( jobModHp * ( approxBaseHp / 100.0f ) ) +
                                         floor( hpMod / 100.0f * ( vitStat - baseStat ) ) );

  result *= hpModPercent;

  return result;
}

uint32_t CalcStats::calculateMaxHp( Chara& chara )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  // TODO: Replace ApproxBaseHP with something that can get us an accurate BaseHP.
  // Is there any way to pull reliable BaseHP without having to manually use a pet for every level, and using the values from a table?
  // More info here: https://docs.google.com/spreadsheets/d/1de06KGT0cNRUvyiXNmjNgcNvzBCCQku7jte5QxEQRbs/edit?usp=sharing

  auto classInfo = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( chara.getClass() ) );
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( chara.getEffectiveLevel() );

  if( !classInfo || !paramGrowthInfo )
    return 0;

  uint8_t level = chara.getEffectiveLevel();

  auto vitMod = chara.getBonusStat( Common::BaseParam::Vitality );
  float baseStat = calculateBaseStat( chara );
  uint16_t vitStat = static_cast< uint16_t >( chara.getStatValue( Common::BaseParam::Vitality ) ) + static_cast< uint16_t >( vitMod );
  uint16_t hpMod = paramGrowthInfo->data().ParamBase;
  uint16_t jobModHp = classInfo->data().Hp;
  float approxBaseHp = 0.0f; // Read above

  approxBaseHp = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::HP ] );

  auto result = static_cast< uint32_t >( floor( jobModHp * ( approxBaseHp / 100.0f ) ) +
                                             floor( hpMod / 100.0f * ( vitStat - baseStat ) ) );

  return result;
}

uint32_t CalcStats::calculateMaxMp( Entity::Player& player )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto classInfo = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( player.getClass() ) );
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( player.getEffectiveLevel() );

  if( !classInfo || !paramGrowthInfo )
    return 0;

  float baseStat = calculateBaseStat( player );
  auto piety = player.getStatValue( Common::BaseParam::Piety );
  uint16_t pietyScalar = paramGrowthInfo->data().ParamBase;
  uint16_t jobModMp = classInfo->data().Mp;
  uint16_t baseMp = paramGrowthInfo->data().Mp;

  uint16_t result = static_cast< uint16_t >( std::floor( floor( piety - baseStat ) * ( pietyScalar / 100.0f ) + baseMp ) *
                                             jobModMp / 100 );

  return result;
}

uint16_t CalcStats::calculateMpCost( const Sapphire::Entity::Chara& chara, uint16_t baseCost )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( chara.getEffectiveLevel() );
  if( !paramGrowthInfo )
    return 0;

  uint16_t mpMod = paramGrowthInfo->data().Mp;
  return baseCost * mpMod / 100;
}


uint16_t CalcStats::blockProbability( const Chara& chara )
{
  auto level = chara.getEffectiveLevel();
  auto blockRate = static_cast< float >( chara.getStatValue( Common::BaseParam::BlockRate ) );
  auto levelVal =  static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );
  if( blockRate <= 0.f || levelVal <= 0.f )
    return 0;
  auto chance = std::floor( 30.f * blockRate / levelVal + 10.f ) + chara.getModifier( Common::ParamModifier::BlockRate );
  return static_cast< uint16_t >( std::clamp( chance, 0.f, 100.f ) );
}

float CalcStats::criticalHitProbability( const Chara& chara )
{
  const auto& baseStats = chara.getStats();
  auto level = chara.getEffectiveLevel();

  // ⌊ 200 × ( CHR - subVal )/ divVal + 50 ⌋ / 10
  // CHR is the critical hit stat. Additional modifiers from (de)buffs get applied at the end
  auto chRate = chara.getStatValueFloat( Common::BaseParam::CriticalHit );

  auto divVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );
  auto subVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::SUB ] );
  chRate = std::floor( 200.f * ( chRate - subVal ) / divVal + 50.f ) / 10.f;

  chRate *= chara.getModifier( Common::ParamModifier::CriticalHitPercent );
  chRate += chara.getModifier( Common::ParamModifier::CriticalHit );

  return std::clamp( chRate, 0.f, 100.f );
}


float CalcStats::potency( uint16_t potency )
{
  return static_cast< float >( potency ) / 100.f;
}

float CalcStats::autoAttackPotency( const Sapphire::Entity::Chara& chara )
{
  uint32_t aaPotency = AUTO_ATTACK_POTENCY;

  if( chara.getRole() == Common::Role::RangedPhysical )
  {
    aaPotency = RANGED_AUTO_ATTACK_POTENCY;
  }

  return aaPotency / 100.f;
}

float CalcStats::weaponDamage( const Sapphire::Entity::Chara& chara, Common::BaseParam calcStat, float weaponDamage )
{
  const auto& baseStats = chara.getStats();
  auto level = chara.getEffectiveLevel();

  auto mainVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::MAIN ] );

  uint32_t jobMod = 1;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto classInfo = exdData.getRow< Excel::ClassJob >( static_cast< uint8_t >( chara.getClass() ) );

  if( !classInfo )
    return 0.f;

  switch( calcStat )
  {
    case Common::BaseParam::Intelligence:
    {
      jobMod = classInfo->data().INT_;
      break;
    }
    case Common::BaseParam::Mind:
    {
      jobMod = classInfo->data().MND;
      break;
    }
    case Common::BaseParam::Strength:
    {
      jobMod = classInfo->data().STR;
      break;
    }
    case Common::BaseParam::Dexterity:
    {
      jobMod = classInfo->data().DEX;
      break;
    }
    case Common::BaseParam::Vitality:
    {
      jobMod = classInfo->data().VIT;
      break;
    }
    case Common::BaseParam::Piety:
    {
      jobMod = classInfo->data().PIE;
      break;
    }
    default:
    {
      jobMod = 100;
      break;
    }
  }

  return ( std::floor( mainVal * jobMod / 1000.f ) + weaponDamage );
}

float CalcStats::calcAttackPower( const Sapphire::Entity::Chara& chara, uint32_t attackPower )
{
  auto level = chara.getEffectiveLevel();
  auto mainVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::MAIN ] );

  if( level <= 50 )
  {
    return Common::Util::trunc( 75 * ( static_cast< float >( attackPower ) - mainVal ) / mainVal, 2 ) + 100;
  }
  else if( level <= 70 )
  {
    return Common::Util::trunc( std::floor( ( level - 50 ) * 2.5f + 75 ) * ( static_cast< float >( attackPower ) - mainVal ) / mainVal, 2 ) + 100;
  }
  else
  {
    return Common::Util::trunc( 165 * ( static_cast< float >( attackPower ) - mainVal ) / mainVal, 2 ) + 100;
  }
}

float CalcStats::getPrimaryPower( const Sapphire::Entity::Chara& chara, Common::BaseParam calcStat )
{
  switch( calcStat )
  {
    case Common::BaseParam::Strength:
    case Common::BaseParam::Dexterity:
    {
      return attackPower( chara );
    }
    case Common::BaseParam::Intelligence:
    {
      return magicAttackPower( chara );
    }
    case Common::BaseParam::Mind:
    {
      return healingMagicPower( chara );
    }

    default:
    {
      return attackPower( chara );
    }
  }
}

float CalcStats::attackPower( const Sapphire::Entity::Chara& chara )
{
  auto power = chara.getStatValue( Common::BaseParam::AttackPower );
  if( chara.isPlayer() && chara.getPrimaryStat() == Common::BaseParam::Dexterity )
    power = static_cast< uint32_t >( power * chara.getModifier( Common::ParamModifier::DexterityPercent ) );
  return calcAttackPower( chara, power );
}

float CalcStats::magicAttackPower( const Sapphire::Entity::Chara& chara )
{
  return calcAttackPower( chara, chara.getStatValue( Common::BaseParam::AttackMagicPotency ) );
}

float CalcStats::healingMagicPower( const Sapphire::Entity::Chara& chara )
{
  return calcAttackPower( chara, chara.getStatValue( Common::BaseParam::HealingMagicPotency ) );
}

float CalcStats::determination( const Sapphire::Entity::Chara& chara )
{
  auto level = chara.getEffectiveLevel();

  auto mainVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::MAIN ] );
  auto divVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );

  return Common::Util::trunc( 130.0f * ( chara.getStatValue( Common::BaseParam::Determination ) - mainVal ) / divVal + 1000, 3 );
}

float CalcStats::tenacity( const Sapphire::Entity::Chara& chara )
{
  auto level = chara.getEffectiveLevel();

  auto subVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::SUB ] );
  auto divVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );

  return std::floor( 100.f * ( chara.getStatValue( Common::BaseParam::Parry ) - subVal ) / divVal + 1000.f ) / 1000.f;
}

float CalcStats::speed( const Sapphire::Entity::Chara& chara )
{
  auto level = chara.getEffectiveLevel();

  auto subVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::SUB ] );
  auto divVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );

  uint32_t speedVal = 0;

  // check whether we use spellspeed or skillspeed
  switch( chara.getPrimaryStat() )
  {
    case Common::BaseParam::Intelligence:
    case Common::BaseParam::Mind:
      speedVal = chara.getStatValue( Common::BaseParam::SpellSpeed );
      break;

    default:
      speedVal = chara.getStatValue( Common::BaseParam::SkillSpeed );
  }

  return Common::Util::trunc( 130.f * ( speedVal - subVal ) / divVal + 1000.f, 3 );
}

uint32_t CalcStats::actionTimeMs( const Entity::Chara& chara, Common::ActionCategory category, uint32_t baseMs )
{
  if( !baseMs || !chara.isPlayer() ||
      ( category != Common::ActionCategory::Spell && category != Common::ActionCategory::Weaponskill ) )
    return baseMs;

  const auto level = chara.getEffectiveLevel();
  if( !level || level >= std::size( levelTable ) )
    return baseMs;

  // Slow affects both the displayed cast and the recast sent by Action::start.
  if( auto arrow = chara.getStatusEffectById( 831 ) ) baseMs = baseMs * ( 100 - arrow->getParam() ) / 100;
  if( chara.getStatusEffectById( 839 ) ) baseMs = baseMs * 95 / 100;
  if( chara.getStatusEffectById( 742 ) ) baseMs = baseMs * 90 / 100;
  if( auto slow = chara.getStatusEffectById( 9 ) )
    baseMs += baseMs / ( slow->getParam() == 5 ? 20 : 5 );
  if( chara.getStatusEffectById( 157 ) ) // Presence of Mind
    baseMs = baseMs * 80 / 100;
  if( chara.getStatusEffectById( 799 ) ) // Fey Wind
    baseMs = baseMs * 97 / 100;
  if( chara.getStatusEffectById( 500 ) || chara.getStatusEffectById( 113 ) ) baseMs = baseMs * 85 / 100;
  else if( chara.getStatusEffectById( 112 ) ) baseMs = baseMs * 90 / 100;
  else if( chara.getStatusEffectById( 111 ) ) baseMs = baseMs * 95 / 100;
  if( category == Common::ActionCategory::Spell && chara.getStatusEffectById( 738 ) )
    baseMs = baseMs * 85 / 100;
  const auto param = category == Common::ActionCategory::Spell ? Common::BaseParam::SpellSpeed : Common::BaseParam::SkillSpeed;
  auto rating = static_cast< int32_t >( chara.getStatValue( param ) );
  if( category == Common::ActionCategory::Spell && chara.getStatusEffectById( 294 ) )
    rating = rating * 120 / 100;
  const auto divisor = levelTable[ level ][ Common::LevelTableEntry::DIV ];
  if( rating <= 0 || !divisor )
    return baseMs;

  // Speed is tiered in thousandths. The client receives the result in hundredths of a second.
  const auto tier = 130 * ( rating - levelTable[ level ][ Common::LevelTableEntry::SUB ] ) / divisor;
  return static_cast< uint32_t >( static_cast< uint64_t >( baseMs ) * std::max( 1, 1000 - tier ) / 10000 ) * 10;
}

float CalcStats::criticalHitBonus( const Sapphire::Entity::Chara& chara )
{
  auto level = chara.getEffectiveLevel();

  auto subVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::SUB ] );
  auto divVal = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );

  return std::floor( 200.f * ( chara.getStatValue( Common::BaseParam::CriticalHit ) - subVal ) / divVal + 1450.f ) / 1000.f;
}

float CalcStats::physicalDefence( const Entity::Chara& chara )
{
  auto divVal = levelTable[ chara.getEffectiveLevel() ][ Common::LevelTableEntry::DIV ];
  return std::floor( 15.f * chara.getStatValue( Common::BaseParam::Defense ) / divVal ) / 100.f;
}

float CalcStats::magicDefence( const Entity::Chara& chara )
{
  auto divVal = levelTable[ chara.getEffectiveLevel() ][ Common::LevelTableEntry::DIV ];
  return std::floor( 15.f * chara.getStatValue( Common::BaseParam::MagicDefense ) / divVal ) / 100.f;
}

uint32_t CalcStats::calcBNpcDamageTaken( const Entity::Chara& source, const Entity::Player& target,
                                         uint32_t damage, uint8_t attackType )
{
  // Lv58 earth sprite, unarmoured targets. Apply the observed curve to ordinary hits.
  // https://ku-so.hatenadiary.jp/entry/2015/11/03/211513
  constexpr float levelModifier[] = { 1.f, 1.f, 1.125f, 1.2f, 1.325f, 1.5f, 1.725f, 2.f };
  const auto difference = std::clamp( source.getEffectiveLevel() - target.getEffectiveLevel(), 0, 7 );
  const auto type = static_cast< Common::ActionType >( attackType );
  const auto defence = type == Common::ActionType::Magical ? magicDefence( target ) : physicalDefence( target );
  const auto taken = target.getModifier( Common::ParamModifier::DamageTakenPercent );
  // NPC potency has no weapon stat. Resolve Virus against the actual attack type.
  float virus = 1.f;
  if( type == Common::ActionType::Magical )
    virus = source.getModifier( Common::ParamModifier::IntelligencePercent );
  else if( type >= Common::ActionType::Slashing && type <= Common::ActionType::Blunt )
    virus = source.getModifier( Common::ParamModifier::StrengthPercent );
  return static_cast< uint32_t >( damage * virus * levelModifier[ difference ] * std::max( 0.f, 1.f - defence ) *
                                  std::max( 0.f, taken ) );
}

float CalcStats::blockStrength( const Sapphire::Entity::Chara& chara )
{
  auto level = chara.getEffectiveLevel();
  auto blockStrength = chara.getStatValueFloat( Common::BaseParam::BlockStrength );
  auto levelVal =  static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );

  if( blockStrength <= 0.f || levelVal <= 0.f )
    return 0.f;
  return std::clamp( std::floor( 30.f * blockStrength / levelVal + 10.f ) / 100.f, 0.f, 1.f );
}

Sapphire::Common::CalcResultType CalcStats::resolvePhysicalHit( const Entity::Chara& source, Entity::Player& target,
                                                                uint32_t& damage, float blockRoll, float parryRoll )
{
  // Raw Intuition guarantees frontal parries and exposes the other directions.
  if( damage && target.hasStatusEffect( 735 ) )
  {
    if( target.isFacingTarget( source, 0.f ) )
    {
      damage = damage * 80 / 100;
      return Common::TypeParry;
    }
    if( !target.hasStatusEffect( 73 ) )
    {
      damage = static_cast< uint32_t >( damage * criticalHitBonus( source ) );
      return Common::TypeCriticalDamageHp;
    }
  }
  // Only frontal physical attacks may be blocked or parried. A block takes priority.
  if( damage && target.isFacingTarget( source, 0.f ) )
  {
    if( ( target.hasStatusEffect( 728 ) || blockRoll < blockProbability( target ) ) && blockStrength( target ) > 0.f )
    {
      damage = static_cast< uint32_t >( damage * ( 1.f - blockStrength( target ) ) );
      return Common::TypeGuard;
    }
    auto level = target.getEffectiveLevel();
    const auto base = static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::SUB ] );
    // Heavensward level 60 parry tests give 565, distinct from the critical hit divisor.
    // Keep the existing level curve where no measurements are available.
    const auto divisor = level == 60 ? 565.f : static_cast< float >( levelTable[ level ][ Common::LevelTableEntry::DIV ] );
    const auto rating = target.getStatValueFloat( Common::BaseParam::Parry );
    const float baseChance = divisor > 0 && rating > 0 ? 10.f + 20.f * ( rating - base ) / divisor : 0.f;
    const float chance = baseChance + ( target.getModifier( Common::ParamModifier::ParryPercent ) - 1.f ) * 100.f;
    if( parryRoll < std::clamp( chance, 0.f, 100.f ) )
    {
      damage = static_cast< uint32_t >( damage * 0.8f );
      return Common::TypeParry;
    }
  }
  return Common::TypeDamageHp;
}

float CalcStats::autoAttack( const Sapphire::Entity::Chara& chara, Common::BaseParam calcStat, float wepDmg )
{
  const auto pPlayer = const_cast< Entity::Chara& >( chara ).getAsPlayer();
  const auto pWeapon = pPlayer ? pPlayer->getEquippedWeapon() : nullptr;
  if( !pWeapon )
    return 0.f;

  return std::floor( weaponDamage( chara, calcStat, wepDmg ) * pWeapon->getDelay() / 3000.f );
}

float CalcStats::healingMagicPotency( const Sapphire::Entity::Chara& chara )
{
  return std::floor( 100.f * ( chara.getStatValue( Common::BaseParam::HealingMagicPotency ) - 292.f ) / 264.f + 100.f ) / 100.f;
}

std::pair< float, Sapphire::Common::CalcResultType > CalcStats::calcAutoAttackDamage( const Sapphire::Entity::Chara& chara, Common::BaseParam calcStat, float wepDmg )
{
  // Skill Speed started affecting auto-attacks in 4.0.
  const auto power = getPrimaryPower( chara, calcStat );
  const auto weapon = autoAttack( chara, calcStat, wepDmg );
  const auto adjusted = std::floor( autoAttackPotency( chara ) * power * determination( chara ) / 1000.f );
  auto factor = std::floor( adjusted * weapon / 100.f );
  Sapphire::Common::CalcResultType hitType = Sapphire::Common::CalcResultType::TypeDamageHp;

  // todo: traits

  if( criticalHitProbability( chara ) > getRandomNumber0To100() )
  {
    factor *= criticalHitBonus( chara );
    hitType = Sapphire::Common::CalcResultType::TypeCriticalDamageHp;
  }

  factor *= 1.0f + ( ( getRandomNumber0To100() - 50.0f ) / 1000.0f );

  factor *= chara.getModifier( Common::ParamModifier::DamageDealtPercent );
  return std::pair( std::max( 0.f, std::floor( factor ) ), hitType );
}

// The higher trait replaces the lower tier. Direct actions and periodic ticks
// both use the same potency calculation before critical hits and variance.
static float actionTraitMultiplier( const Chara& actor, bool healing )
{
  using Sapphire::Common::ClassJob;
  const auto level = actor.getEffectiveLevel();
  switch( actor.getClass() )
  {
    case ClassJob::Conjurer: case ClassJob::Whitemage:
    case ClassJob::Arcanist: case ClassJob::Summoner: case ClassJob::Scholar:
    case ClassJob::Thaumaturge: case ClassJob::Blackmage:
      return level >= 40 ? 1.30f : level >= 20 ? 1.10f : 1.f;
    case ClassJob::Astrologian:
      return level >= 40 ? 1.30f : level >= 32 ? 1.10f : 1.f;
    case ClassJob::Archer: case ClassJob::Bard: case ClassJob::Machinist:
      return healing ? 1.f : level >= 40 ? 1.20f : level >= 20 ? 1.10f : 1.f;
    default: return 1.f;
  }
}

// BNpcs have no equipped weapon. Use the same level-based potency scale for damage and healing.
// Estimate a normal swing from the threat curve, calibrated to unarmoured hits of 111 at Lv46 and 151 at Lv48.
// https://jp.finalfantasyxiv.com/lodestone/character/3228464/blog/998907/
// https://jp.finalfantasyxiv.com/lodestone/character/3744274/blog/733490/
static float calcBNpcPotency( const Chara& chara, uint32_t potency, bool healing = false )
{
  const auto base = levelTable[ chara.getLevel() ][ Sapphire::Common::LevelTableEntry::THREAT ];
  auto amount = base * 2.25f * potency / CalcStats::AUTO_ATTACK_POTENCY;
  // Ordinary NPC potency ignores attributes. Apply trained strength or
  // mind to both initial hits and periodic effects from the companion.
  const auto* npc = dynamic_cast< const BNpc* >( &chara );
  if( auto owner = npc ? npc->getBuddyOwner() : nullptr )
  {
    if( SummonedPet::identify( *npc ) )
    {
      // Summons have their own buffs and never receive chocobo skill bonuses.
      // Only a summoned actor inherits its owner's tier. Turrets use
      // Machinist's damage-only bonus, while fairies also inherit healing.
      amount *= actionTraitMultiplier( *owner, healing );
      if( npc->getStatusEffectById( 187 ) ) amount *= 1.4f;
      if( !healing && npc->getStatusEffectById( 192 ) ) amount *= 1.4f;
      return amount;
    }
    const auto& skill = owner->battleBuddy().progress().skills;
    const auto def = skill[ BattleBuddy::Defense ], atk = skill[ BattleBuddy::Attack ], heal = skill[ BattleBuddy::Healing ];
    const int bonus = healing ? ( heal >= 2 ) * 10 + ( heal >= 8 ) * 15 :
        ( def >= 2 ) * 5 + ( def >= 8 ) * 5 + ( atk >= 2 ) * 5 + ( atk >= 8 ) * 10;
    amount *= 1.f + bonus / 100.f;
  }
  return amount;
}

std::pair< float, Sapphire::Common::CalcResultType > CalcStats::calcActionDamage( const Sapphire::Entity::Chara& chara, uint32_t ptc, Common::BaseParam calcStat, float wepDmg, uint8_t actionAspect, bool forceCritical, bool allowCritical )
{
  // D = ⌊ f(pot) × f(wd) × f(ap) × f(det) × f(tnc) × traits ⌋
  // × f(chr) ⌋ × f(dhr) ⌋ × rand[ 0.95, 1.05 ] ⌋ buff_1 ⌋ × buff_1 ⌋ × buff... ⌋

  auto pot = potency( static_cast< uint16_t >( ptc ) );
  auto ap = getPrimaryPower( chara, calcStat );
  auto det = determination( chara );
  auto wd = weaponDamage( chara, calcStat, wepDmg );
  auto damageDealtMod = chara.getModifier( Common::ParamModifier::DamageDealtPercent );
  if( calcStat == Common::BaseParam::Intelligence )
    damageDealtMod *= chara.getModifier( Common::ParamModifier::MagicDamagePercent );

  float factor;
  if( chara.isBattleNpc() )
  {
    factor = calcBNpcPotency( chara, ptc );
  }
  else
  {
    factor = std::floor( std::floor( pot * ap * det ) / 1000 );
    factor = std::floor( std::floor( factor * wd ) / 100 );
    factor *= actionTraitMultiplier( chara, false );
  }
  Sapphire::Common::CalcResultType hitType = Sapphire::Common::CalcResultType::TypeDamageHp;

  if( allowCritical && ( forceCritical || criticalHitProbability( chara ) > getRandomNumber0To100() ) )
  {
    factor *= criticalHitBonus( chara );
    hitType = Sapphire::Common::CalcResultType::TypeCriticalDamageHp;
  }

  factor *= 1.0f + ( ( getRandomNumber0To100() - 50.0f ) / 1000.0f );

  // todo: buffs
  
  // Elemental aspect modifiers.
  // Modifier order is the same as the action aspect order, so we can just add the action aspect to the enum value of the first modifier to get the correct one.
  if( actionAspect != 0 && actionAspect < 8 )
  {
    auto modifier = static_cast<Common::ParamModifier>( static_cast<uint16_t>( Common::ParamModifier::ElementalNoneDamagePercent ) + actionAspect );
    damageDealtMod *= chara.getModifier( modifier );
  }

  factor *= damageDealtMod;
  return std::pair( std::max( 0.f, std::floor( factor ) ), hitType );
}

std::pair< float, Sapphire::Common::CalcResultType > CalcStats::calcActionHealing( const Sapphire::Entity::Chara& chara, uint32_t ptc, float wepDmg, bool physical )
{
  float factor;
  if( chara.isBattleNpc() )
  {
    factor = calcBNpcPotency( chara, ptc, true );
  }
  else
  {
    // Preserve fractional potency through the weapon and healing power stages.
    const auto stat = physical ? ( chara.getPrimaryStat() == Common::BaseParam::Dexterity ?
                                  Common::BaseParam::Dexterity : Common::BaseParam::Strength ) : Common::BaseParam::Mind;
    const float power = physical ? getPrimaryPower( chara, stat ) : healingMagicPower( chara );
    const float weapon = weaponDamage( chara, stat, wepDmg );
    const float adjusted = std::floor( ptc * power * determination( chara ) / 100000.f );
    factor = std::floor( adjusted * weapon / 100.f );
    factor *= actionTraitMultiplier( chara, true );
  }

  if( !physical && chara.getStatusEffectById( World::Action::ClericStanceStatus ) )
    factor *= 0.8f;

  Sapphire::Common::CalcResultType hitType = Sapphire::Common::CalcResultType::TypeRecoverHp;

  if( criticalHitProbability( chara ) > getRandomNumber0To100() )
  {
    factor *= criticalHitBonus( chara );
    hitType = Sapphire::Common::CalcResultType::TypeCriticalRecoverHp;
  }

  factor *= 1.0f + ( ( getRandomNumber0To100() - 50.0f ) / 1000.0f );
  return std::pair( std::max( 0.f, std::floor( factor ) ), hitType );
}

int32_t CalcStats::calcAggro( const Sapphire::Entity::Chara& source, int32_t value, float actionAggroModifier )
{
  int32_t aggro = static_cast< int32_t >( value * actionAggroModifier * source.getModifier( Common::ParamModifier::EnmityPercent ) );
  auto aggroMod = 1 - ( source.getModifier( Common::ParamModifier::EnmityReduction ) / 100 );
  return aggro * aggroMod;
}

int32_t CalcStats::calcStatusAggro( const Sapphire::Entity::Chara& source )
{
  int32_t aggro = static_cast< int32_t >( levelTable[ source.getEffectiveLevel() ][ Common::LevelTableEntry::THREAT ] );
  auto aggroMod = 1 - ( source.getModifier( Common::ParamModifier::EnmityReduction ) / 100 );
  return static_cast< int32_t >( aggro * aggroMod * source.getModifier( Common::ParamModifier::EnmityPercent ) );
}

uint32_t CalcStats::calcMpRefresh(uint32_t potency, uint8_t level)
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto paramGrowthInfo = exdData.getRow< Excel::ParamGrow >( level );

  if (!paramGrowthInfo)
  {
    Logger::error( "Failed to read paramgrow exd when calculating MP refresh!" );
    // Just assume max level (60) if we fail to read the file
    return std::floor( potency * 0.884f );
  }

  uint32_t mpMod = paramGrowthInfo->data().Mp;
  return std::floor( potency * mpMod / 1000 );
}

uint32_t CalcStats::primaryStatValue( const Sapphire::Entity::Chara& chara )
{
  return chara.getStatValue( chara.getPrimaryStat() );
}

float CalcStats::getRandomNumber0To100()
{
  if( !rnd )
  {
    rnd = std::make_unique< Common::Random::RandGenerator< float > >( Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< float >( 0, 100 ) );
  }
  return rnd->next();
}
