#include "TestSuites.h"

#include <Action/Action.h>
#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include <Manager/EventMgr.h>
#include <Manager/MapMgr.h>
#include <Manager/QuestMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Quest/QuestRequirements.h>
#include <Quest/TribalFate.h>
#include <Quest/Ixal.h>
#include <Quest/Relic.h>
#include <Quest/ZodiacDuty.h>
#include <xiv_offline/Workshop.h>
#include <Script/NativeScriptMgr.h>
#include <Script/ScriptMgr.h>
#include <Service.h>
#include <Navi/NaviProvider.h>
#include <StatusEffect/StatusEffect.h>
#include <WorldServer.h>
#include <Territory/InstanceObjectCache.h>
#include <Territory/Territory.h>

using namespace Sapphire;
using namespace Sapphire::World;

bool Tests::testRegionalQuests()
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto& events = Common::Service< Manager::EventMgr >::ref();
  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref().getNativeScriptHandler();
  auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
  auto& cache = Common::Service< InstanceObjectCache >::ref();

  auto failed = []( uint32_t id, int line ) {
    Logger::error( "Regional quest {} failed at line {}", id, line );
    return false;
  };

  // These are the new routes, grouped by the last scene of their offer.
  // Reject each offer, then accept it using a preallocated journal slot.
  struct Offer
  {
    uint16_t accept;
    std::vector< uint32_t > ids;
  };
  const Offer offers[] = {
    { 1, {
      66655, 66656, 66657, 66658, 66659, 66660, 66661, 66662, 66663, 67115,
      66971, 66972, 66998, 67000, 66676, 66677, 65742, 65892, 65893, 65894,
      65895, 65896, 65897, 66096, 66097, 67823, 67206
    } },
    { 1, {
      67001, 67002, 67003, 67004, 67005, 67006, 67007, 67008, 67009, 67023,
      67024, 67025, 67026, 67027, 67028, 67029, 67030, 67031, 67032, 67033,
      67034, 67035, 67036, 67037, 67038, 67039, 67040, 67041, 67042, 67043,
      67044, 67045, 67046, 67047, 67048, 67049, 67050, 67051, 67052, 67053,
      67054, 67055, 67056, 67057, 67058, 67059, 67102, 67103, 67104, 67105
    } },
    { 1, {
      66767, 66777, 66787, 66802, 66812, 66822, 66874, 66917, 66926, 66929, 66937, 66935,
      66901, 66759, 66769, 66778, 66779, 66803, 66758, 66768, 66794, 66804, 66813, 66760,
      66770, 66780, 66795, 66862, 66868, 66766, 66861, 66903, 66863, 66783, 66763, 66805,
      66821, 66916, 66793, 66796, 66808, 66814, 66817, 66765, 66775, 66785, 66771, 66801,
      66810, 66930, 66931, 66933, 66939, 66944, 66865, 66918, 66923, 66928, 66934, 66943,
      66781, 66800, 66820, 66872, 66900, 66908, 66915, 66932, 66945, 66755, 66762, 66772,
      66782, 66797, 66807, 66756, 66757, 66790, 66791, 66792, 66858, 66859, 66860, 66912,
      66913, 66914, 66761, 66864, 66922, 66942, 66936, 66940, 66907, 66798, 66809, 66811,
      66819, 66879, 66919, 66924, 66938, 66816, 66869, 66876, 66878, 66880, 66902, 66920,
      66921, 66815, 66870, 66905, 66909, 66866, 66867, 66877, 66906, 66873, 66941, 66776,
      66875, 66904, 66764, 66774, 66786, 66806, 66927, 66773, 66784, 66799, 66818, 66871
    } },
    { 1, {
      66753, 66754, 66789, 66856, 66857, 66910, 67685, 67686, 67664, 66699, 66950, 66700,
      66701, 66702, 66829, 66832
    } },
    { 2, {
      65551, 65553, 65554, 66911
    } },
    { 1, {
      65630, 65966, 65967, 67061, 67062, 65632, 65700, 65969, 66844, 66744, 66751, 66925,
      66947, 66745, 66752, 66946, 66959, 67095, 66958, 67060, 66966, 65782, 66740, 66741,
      66742, 66743, 66851, 66852, 66853, 66854, 66974, 66975, 66976, 66977, 65702, 65738,
      65739, 65740, 66026, 66027, 66028, 66029, 66038, 67017, 67018, 67019, 67020, 67021,
      67067, 67068, 67069, 67106, 67107, 67108, 67109, 67110, 67111, 67112, 67113, 65569,
      65572, 65776, 65777, 65778, 65779, 65780, 66032, 65898
    } },
    { 0, {
      65820, 65838
    } },
    { 1, {
      66847, 66671, 66034, 66845, 65602, 66075, 66194
    } },
    { 90, {
      66186
    } },
    { 0, {
      65806, 66487
    } },
    { 1, {
      66736, 66737, 66738, 66739, 67010, 66030, 66731, 66732, 66733, 66734, 66948, 67066,
      65626, 66850, 65580, 65601, 66654, 66424, 66427, 66429, 66437, 66450, 66452, 66471,
      66472, 66478, 66479, 66480, 66484, 66485, 66486, 66493, 66501, 66521, 66523, 66530,
      66531, 66533, 66535, 66536, 66554, 66558, 66559, 66560, 66564, 66571, 66576
    } },
    { 2, {
      66031, 66849, 65579
    } },
    { 50, {
      66190
    } },
    { 1, {
      66428, 66430, 66434, 66438, 66439, 66440, 66451, 66456, 66464, 66467, 66469, 66525,
      66527, 66555, 66562, 66563, 66695, 66735
    } },
    { 0, {
      65803, 65804, 65805, 65817, 65818, 65819, 65835, 65836, 65837, 66183, 66184, 66185,
      66187, 66188, 66189, 66191, 66192
    } },
    { 1, {
      65599, 65600, 66033, 66072, 66073, 66074, 66193, 66431, 66435, 66436, 66441, 66449,
      66454, 66455, 66458, 66459, 66465, 66466, 66468, 66470, 66481, 66482, 66483, 66494,
      66500, 66502, 66524, 66526, 66528, 66529, 66532, 66534, 66552, 66556, 66557, 66561,
      66565, 66566, 66567, 66568, 66569, 66570, 66640, 66641, 66642, 66651, 66652, 66653,
      66696, 66730, 66846, 66949, 67063, 67064, 67065
    } },
    { 1, {
      65968, 67094, 65662, 65681, 65698, 65691, 65749, 67096, 66369, 66370, 66371, 66373,
      66374, 66388, 66389, 66395, 66397, 66399, 66400, 66401, 66402, 66403, 66404, 66409
    } },
    { 2, { 65680, 65757, 65682, 65979, 65684, 65690, 65980, 65550, 65552 } },
    { 0, {
      65587, 65597, 65671, 65672, 65673, 65676, 65677, 65678, 65704, 65705, 65741, 65745,
      65790, 65810, 65828, 66071, 66113, 66146
    } },
    { 1, {
      65642, 65675, 66300, 66359, 66360, 66361, 66362, 66363, 66364, 66365, 66366, 66372,
      66377, 66378, 66380, 66385, 66387, 66394, 66396, 66406, 66410, 66411, 66415, 66416,
      66457, 66550, 66968
    } },
    { 0, {
      65652, 65656, 65758, 65759, 65760, 65761, 65762, 65763, 65765, 65767, 65791, 65793,
      65794, 65795, 65796, 65798, 65799, 65800, 65801, 65802, 65812, 65813, 65814, 65815,
      65816, 65830, 65831, 65832, 65833, 65834, 65840, 65844, 65848, 65849, 65852, 65854,
      65857, 65858, 65862, 65865, 65866, 65867, 65868, 65869, 65870, 65871, 65873, 65878,
      65885, 65886, 65887, 65888, 65889, 65933, 65934, 65935, 65936, 65937, 65938, 65939,
      65940, 65941, 65942, 65943, 65944, 65945, 65946, 65947, 65948, 65949, 65950, 65951,
      65952, 65953, 66002, 66003, 66004, 66006, 66007, 66008, 66009, 66010, 66011, 66012,
      66013, 66014, 66016, 66017, 66018, 66019, 66020, 66021, 66039, 66040, 66041, 66042,
      66066, 66067, 66068, 66081, 66090, 66091, 66094, 66098, 66102, 66103, 66109, 66114,
      66116, 66117, 66118, 66119, 66120, 66123, 66125, 66126, 66127, 66128, 66129, 66147,
      66149, 66150, 66151, 66152, 66153, 66160, 66161, 66162, 66163, 66164, 66165, 66166,
      66167, 66168, 66169, 66170, 66171, 66173, 66174, 66175, 66176, 66178, 66223, 66225, 66226,
      66229, 66233, 66315, 66585, 66643
    } },
    { 1, {
      65594, 65595, 65646, 65688, 65748, 65764, 65773, 65774, 65783, 65784, 65785, 65787,
      65788, 65811, 65823, 65825, 65826, 65829, 65845, 65846, 65847, 65850, 65851, 65853,
      65855, 65856, 65861, 65872, 65874, 65875, 65876, 65877, 65890, 65924, 65992, 65993,
      65994, 65995, 65996, 65997, 66005, 66022, 66023, 66064, 66069, 66080, 66088, 66089,
      66234, 66271, 66272, 66285, 66286, 66287, 66289, 66290, 66291, 66294, 66295, 66296,
      66316, 66317, 66349, 66591, 66597, 66609, 66627, 66633, 66639, 66644, 66645, 66646,
      66647, 66648, 66649, 66650, 66678, 66679, 66680, 66681, 66682, 66683, 66684, 66685,
      66686, 66687, 66688, 66703, 66704, 66705, 66706, 66707, 66708, 66709, 66710, 66746,
      65772, 65786, 65972, 66101, 66112, 66824, 66828, 66838, 67070,
      66749, 66750, 66825, 66826, 66827, 66830, 66831, 66833, 66834, 66835, 66836, 66837,
      66839, 66840, 66951, 66952, 66962, 66963, 66965, 66967, 66969, 66970, 66973, 66999, 67071,
      67072, 67073, 67074, 67075, 67076, 67077, 67078, 67079, 67082, 67660, 67661, 67662,
      67663, 67669, 67670, 67671, 67672, 67673, 67674, 67675, 67676, 67677, 67742, 67754,
      67755, 67756, 67757, 67758, 67759, 67760, 67865, 67866, 67867
    } },
    { 2, {
      66087, 66224, 66228, 66230, 66231, 66232, 66841, 66842, 66843
    } },
    { 90, {
      65766, 66015
    } },
    { 255, {
      65714, 65715, 65973, 66024, 66025, 66082, 66177, 66670
    } },
  };
  // An old clear cannot advance the newly accepted job quest. A new
  // completion of the same duty can, but only on the requested job.
  for( const auto& w : Relic::weapons )
  {
    auto member = Entity::make_Player();
    auto row = exd.getRow< Excel::Quest >( w.quest );
    auto& maps = Common::Service< Manager::MapMgr >::ref();
    if( !row || !exd.getRow< Excel::Item >( w.precursor ) || !exd.getRow< Excel::Item >( w.materiaItem ) )
      return failed( w.quest, __LINE__ );
    member->setClassJob( w.job );
    member->setLevel( 50 );
    if( maps.canAcceptQuest( *member, w.quest, row->data() ) )
      return failed( w.quest, __LINE__ );
    for( auto id : row->data().PrevQuest )
      if( id )
        member->updateQuestsCompleted( id );
    if( maps.questOfferState( *member, w.quest, row->data().Client, row->data() ) !=
        Event::EventHandler::QuestAvailability::Available )
      return failed( w.quest, __LINE__ );

    auto& quest = member->getQuestByIndex( 0 );
    auto& progress = member->getDutyProgress();
    quest = Quest( static_cast< uint16_t >( w.quest ), 4, 0 );
    progress.onQuest( *member, quest );
    if( !progress.isUnlocked( 20019 ) || progress.isUnlocked( 20020 ) || Relic::eligible( *member, w.quest ) )
      return failed( w.quest, __LINE__ );
    member->setClassJob( Common::ClassJob::Rogue );
    progress.complete( *member, 20019 );
    if( quest.getSeq() != 4 )
      return failed( w.quest, __LINE__ );
    member->setClassJob( w.job );
    progress.complete( *member, 20019 );
    if( quest.getSeq() != 5 || quest.getUI8BH() != 1 )
      return failed( w.quest, __LINE__ );
    quest = Quest( static_cast< uint16_t >( w.quest ), 7, 0 );
    if( !Relic::credit( quest, 14, w.job, 0 ) || quest.getSeq() != 8 || !quest.getUI8BH() )
      return failed( w.quest, __LINE__ );
    quest = Quest( static_cast< uint16_t >( w.quest ), 12, 0 );
    progress.restore( *member );
    if( !progress.isUnlocked( 20020 ) || Relic::credit( quest, 20020, w.job, w.precursor ) ||
        !Relic::credit( quest, 20020, w.job, w.unfinished ) || quest.getSeq() != 13 )
      return failed( w.quest, __LINE__ );
    quest.setSeq( 15 );
    if( Relic::credit( quest, 20005, w.job, 0 ) || !Relic::credit( quest, 20004, w.job, 0 ) ||
        !Relic::credit( quest, 20006, w.job, 0 ) || !Relic::credit( quest, 20005, w.job, 0 ) ||
        quest.getSeq() != 18 || !quest.getUI8BH() || !quest.getUI8BL() || !quest.getUI8CH() )
      return failed( w.quest, __LINE__ );
  }
  {
    auto member = Entity::make_Player();
    if( Relic::eligible( *member, 66971 ) || Relic::eligible( *member, 65897 ) || Relic::eligible( *member, 67823 ) )
      return failed( 66971, __LINE__ );
    Quest pair( 65893 - 65536, 2, 0 );
    if( ZodiacDuty::credit( pair, 21 ) || !ZodiacDuty::credit( pair, 20 ) || ZodiacDuty::credit( pair, 20 ) ||
        !ZodiacDuty::credit( pair, 13 ) || pair.getSeq() != 3 || !pair.getUI8BH() || !pair.getUI8BL() || pair.getUI8CH() )
      return failed( 65893, __LINE__ );
    Quest triple( 65896 - 65536, 3, 0 );
    if( !ZodiacDuty::credit( triple, 24 ) || !ZodiacDuty::credit( triple, 14 ) || ZodiacDuty::credit( triple, 24 ) ||
        !ZodiacDuty::credit( triple, 17 ) || triple.getSeq() != 4 || !triple.getUI8BH() || !triple.getUI8BL() ||
        !triple.getUI8CH() || triple.getUI8CL() || triple.getUI8DH() )
      return failed( 65896, __LINE__ );
    Quest daily( 66677 - 65536, 1, 0 );
    if( ZodiacDuty::credit( daily, 16 ) || !ZodiacDuty::credit( daily, 32 ) || daily.getSeq() != 255 )
      return failed( 66677, __LINE__ );
  }

  // Call of the Wild requires all five final stories and offers just the
  // player's company entry, even if they later switch companies.
  for( const auto& [ company, lead ] : std::initializer_list< std::pair< uint8_t, uint32_t > >{
         { 2, 67001 }, { 1, 67002 }, { 3, 67003 } } )
  {
    auto member = Entity::make_Player();
    member->setGrandCompany( company );
    member->setClassJob( Common::ClassJob::Rogue );
    member->setLevel( 50 );
    for( auto id : { 66757, 66792, 66860, 66914, 67028 } )
      member->updateQuestsCompleted( id );
    auto& maps = Common::Service< Manager::MapMgr >::ref();
    if( QuestRequirements::alliedOffer( *member, lead ) )
      return failed( lead, __LINE__ );
    member->updateQuestsCompleted( 67029 );
    for( uint32_t id = 67001; id <= 67003; ++id )
    {
      auto entry = exd.getRow< Excel::Quest >( id );
      if( !entry || ( maps.questOfferState( *member, id, entry->data().Client, entry->data() ) ==
                      Event::EventHandler::QuestAvailability::Available ) != ( lead == id ) )
        return failed( id, __LINE__ );
    }
    member->updateQuestsCompleted( lead );
    auto next = exd.getRow< Excel::Quest >( 67004 );
    if( !next || !maps.canAcceptQuest( *member, 67004, next->data() ) ||
        QuestRequirements::alliedOffer( *member, lead ) )
      return failed( lead, __LINE__ );
    member->updateQuestsCompleted( TribalJournal::friendsForever );
    for( uint8_t tribe = 1; tribe <= 5; ++tribe )
    {
      const auto rank = member->tribalRank( tribe );
      if( rank != TribalJournal::alliedRank ||
          !member->tribalJournal().eligible( tribe, rank, 1, true ) ||
          member->tribalJournal().eligible( tribe, rank, 1, false ) )
        return failed( TribalJournal::friendsForever, __LINE__ );
    }
  }
  static_assert( TribalJournal::ixalAward( static_cast< uint16_t >( 67105 ), 1 ) == 50 );
  static_assert( TribalJournal::ixalAward( static_cast< uint16_t >( 67030 ), 1 ) == 20 );
  static_assert( std::size( Ixal::components ) == 39 );
  // Ensure the live recipe catalogue admits all ten precursor weapons and
  // all eight high quality commissions, restricted to the correct crafts.
  for( const auto& [ product, job ] : std::initializer_list< std::pair< uint32_t, uint8_t > >{
         { 1810, 9 }, { 1670, 9 }, { 1740, 12 }, { 1879, 8 }, { 2102, 11 },
         { 2049, 14 }, { 1949, 8 }, { 2202, 14 }, { 2201, 14 }, { 9224, 14 },
         { 9510, 11 }, { 9511, 8 }, { 9512, 10 }, { 9513, 9 }, { 9514, 12 }, { 9515, 14 }, { 9516, 15 }, { 9517, 13 } } )
    for( int craft = 8; craft <= 15; ++craft )
      if( !!Workshop::relicRecipe( static_cast< Common::ClassJob >( craft ), product ) != ( craft == job ) )
        return failed( product, __LINE__ );
  if( Relic::atma( 148 ) != 7851 || Relic::atma( 138 ) != 7862 || Relic::atma( 155 ) ||
      Relic::dutyStage( 14 ) != 3 || Relic::dutyStage( 27 ) != 5 || Relic::dutyStage( 20024 ) != 7 ||
      Relic::dutyStage( 20019 ) )
    return failed( 66971, __LINE__ );

  std::set< uint32_t > ixalRecipes;
  for( const auto& entry : Ixal::components )
  {
    for( int job = static_cast< int >( Common::ClassJob::Carpenter ); job <= static_cast< int >( Common::ClassJob::Culinarian ); ++job )
    {
      auto id = Workshop::ixalRecipe( static_cast< Common::ClassJob >( job ), entry.product );
      if( !id || !ixalRecipes.insert( id ).second || Workshop::ixalRecipe( Common::ClassJob::Miner, entry.product ) )
        return failed( entry.quest, __LINE__ );
    }
    auto crafter = Entity::make_Player();
    if( !exd.getRow< Excel::Item >( entry.material ) || !exd.getRow< Excel::Item >( entry.product ) ||
        !exd.getRow< Excel::Status >( entry.status ) || Ixal::recipe( entry.product ) != &entry ||
        Ixal::canCraft( *crafter, entry ) )
      return failed( entry.quest, __LINE__ );
    crafter->getQuestByIndex( 0 ) = Quest( static_cast< uint16_t >( entry.quest ), entry.sequence, 0 );
    if( Ixal::canCraft( *crafter, entry ) )
      return failed( entry.quest, __LINE__ );
  }
  for( const auto& request : Ixal::requests )
  {
    auto marker = exd.getRow< Excel::Level >( request.marker );
    Quest gathering( static_cast< uint16_t >( request.quest ), request.sequence, 0 );
    if( !marker || !marker->data().TerritoryType || Ixal::gather( gathering, request, 0 ) )
      return failed( request.quest, __LINE__ );
    if( request.second )
    {
      for( int i = 0; i < 5; ++i )
        if( !Ixal::gather( gathering, request, request.second ) )
          return failed( request.quest, __LINE__ );
      if( Ixal::gather( gathering, request, request.second ) )
        return failed( request.quest, __LINE__ );
    }
    for( int i = 0; i < request.count; ++i )
      if( gathering.getSeq() != request.sequence || !Ixal::gather( gathering, request, request.item ) )
        return failed( request.quest, __LINE__ );
    if( gathering.getSeq() != request.sequence + 1 || Ixal::gather( gathering, request, request.item ) )
      return failed( request.quest, __LINE__ );
  }

  // Level seven requires seven distinct deliveries, even after a relog.
  {
    auto carrier = Entity::make_Player();
    carrier->setClassJob( Common::ClassJob::Rogue );
    carrier->setLevel( 50 );
    auto& maps = Common::Service< Manager::MapMgr >::ref();
    auto delivery = exd.getRow< Excel::Quest >( 67107 );
    auto tribal = exd.getRow< Excel::Quest >( 66754 );
    if( !delivery || !tribal )
      return failed( 67107, __LINE__ );
    for( uint32_t id : { 67017, 67018, 67019, 67020, 67021, 67067, 67067 } )
      carrier->updateQuestsCompleted( id );
    if( maps.canAcceptQuest( *carrier, 67107, delivery->data() ) )
      return failed( 67107, __LINE__ );
    carrier->updateQuestsCompleted( 67068 );
    if( !maps.canAcceptQuest( *carrier, 67107, delivery->data() ) )
      return failed( 67107, __LINE__ );
    using OfferState = Event::EventHandler::QuestAvailability;
    for( auto first : TribalJournal::firstStory )
    {
      auto lead = exd.getRow< Excel::Quest >( first - 1 );
      if( !lead || maps.questOfferState( *carrier, first - 1, lead->data().Client, lead->data() ) != OfferState::Invisible )
        return failed( first - 1, __LINE__ );
    }
    carrier->updateQuestsCompleted( 66488 );
    for( auto first : TribalJournal::firstStory )
    {
      auto lead = exd.getRow< Excel::Quest >( first - 1 );
      if( maps.questOfferState( *carrier, first - 1, lead->data().Client, lead->data() ) != OfferState::Available )
        return failed( first - 1, __LINE__ );
    }
    if( maps.canAcceptQuest( *carrier, 66754, tribal->data() ) )
      return failed( 66754, __LINE__ );
    carrier->updateQuestsCompleted( 66753 );
    if( !maps.canAcceptQuest( *carrier, 66754, tribal->data() ) )
      return failed( 66754, __LINE__ );
  }

  // Check all five ARR tribes and both sides of the daily reset.
  {
    constexpr uint64_t reset = 100 * 86400 + 15 * 3600;
    static_assert( TribalJournal::dayAt( reset - 1 ) == 99 && TribalJournal::dayAt( reset ) == 100 );
    TribalJournal journal;
    for( uint16_t questId = 1; questId <= 12; ++questId )
      if( !journal.accept( questId, 99 ) || journal.accept( questId, 99 ) )
        return failed( questId, __LINE__ );
    if( journal.accept( 13, 99 ) )
      return failed( 13, __LINE__ );
    journal.abandon( 4 );
    if( !journal.accept( 13, 99 ) || !journal.accept( 1, 100 ) || journal.accepted[ 1 ] ||
        journal.accept( 1, 100 ) || journal.accept( 2, 99 ) )
      return failed( 1, __LINE__ );

    auto& maps = Common::Service< Manager::MapMgr >::ref();
    for( uint8_t tribe = 1; tribe <= 5; ++tribe )
    {
      auto subject = Entity::make_Player();
      subject->setClassJob( tribe == 5 ? Common::ClassJob::Carpenter : Common::ClassJob::Rogue );
      subject->setLevel( 50 );
      constexpr uint32_t dailyIds[] = { 66758, 66793, 66861, 66915, 67030 };
      const auto daily = dailyIds[ tribe - 1 ];
      auto row = exd.getRow< Excel::Quest >( daily );
      if( !row || maps.canAcceptQuest( *subject, daily, row->data() ) )
        return failed( daily, __LINE__ );
      const auto intro = TribalJournal::firstStory[ tribe - 1 ];
      subject->updateQuestsCompleted( intro );
      if( subject->tribalRank( tribe ) != 1 ||
          maps.questOfferState( *subject, daily, row->data().Client, row->data() ) !=
            Event::EventHandler::QuestAvailability::Available )
        return failed( daily, __LINE__ );
      for( uint8_t rank = 1; rank < TribalJournal::maxRank( tribe ); ++rank )
      {
        journal.reputation[ tribe - 1 ] = 0;
        if( journal.eligible( tribe, rank, rank, false ) || !journal.eligible( tribe, rank, rank, true ) ||
            journal.eligible( tribe, rank, rank + 1, true ) )
          return failed( daily, __LINE__ );
        journal.credit( tribe, rank, 2000 );
        if( !journal.eligible( tribe, rank, rank, false ) ||
            journal.reputation[ tribe - 1 ] != TribalJournal::thresholds[ rank ] )
          return failed( daily, __LINE__ );
        subject->updateQuestsCompleted( intro + rank );
        if( subject->tribalRank( tribe ) != rank + 1 )
          return failed( intro + rank, __LINE__ );
      }
    }
  }

  size_t tested = 0;
  for( const auto& offer : offers )
  {
    for( auto id : offer.ids )
    {
      auto row = exd.getRow< Excel::Quest >( id );
      auto script = scripts.getScript< ScriptAPI::QuestScript >( id );
      if( !row || !script || !row->data().ClassLevel || row->data().ClassLevel > 50 )
        return failed( id, __LINE__ );

      const auto giver = row->data().Client;
      auto pPlayer = Entity::make_Player();
      pPlayer->setId( 0x1000000a );
      if( QuestRequirements::isJobUnlock( row->data() ) )
      {
        // The script checks the equipped class on each conversation.
        auto train = [ & ]( uint32_t category, uint8_t level ) {
          auto group = exd.getRow< Excel::ClassJobCategory >( category );
          if( !group )
            return false;
          const auto& classes = group->data().ClassJob;
          for( size_t i = 1; i < std::size( classes ); ++i )
          {
            if( !classes[ i ] )
              continue;
            pPlayer->setClassJob( static_cast< Common::ClassJob >( i ) );
            pPlayer->setLevel( level );
            return true;
          }
          return false;
        };
        if( !train( row->data().ClassJob2, row->data().ClassLevel2 ) ||
            !train( row->data().ClassJob, row->data().ClassLevel ) )
          return failed( id, __LINE__ );
      }
      auto& quest = pPlayer->getQuestByIndex( 0 );
      quest = Quest( static_cast< uint16_t >( id ), 0, 0 );
      if( id == 65968 )
      {
        if( script->getQuestAvailability( *pPlayer, id ) != Event::EventHandler::QuestAvailability::Invisible )
          return failed( id, __LINE__ );
        for( auto mount : { 28, 29, 30, 31, 40, 43 } )
          pPlayer->unlockMount( mount );
        if( script->getQuestAvailability( *pPlayer, id ) != Event::EventHandler::QuestAvailability::Available )
          return failed( id, __LINE__ );
      }
      auto talk = [ & ] {
        events.eventStart( *pPlayer, giver, id, Event::EventHandler::Talk, 0, 0 );
        script->onTalk( quest, *pPlayer, giver );
        return pPlayer->getEvent( id ) && pPlayer->getEvent( id )->acceptsReturn( 0 );
      };
      if( !talk() )
        return failed( id, __LINE__ );
      events.handleReturnEventScene( *pPlayer, id, 0, 0, 1, { 0 } );
      if( quest.getSeq() || pPlayer->isQuestCompleted( id ) )
        return failed( id, __LINE__ );

      // Immediate guild registrations have no journal entry. Transfers are
      // checked separately so the test never moves a disconnected player.
      if( offer.accept != 255 )
      {
        if( !talk() )
          return failed( id, __LINE__ );
        for( uint16_t scene = 0; scene <= offer.accept; ++scene )
        {
          if( offer.accept > 2 && scene == 1 )
            scene = offer.accept;
          if( !pPlayer->getEvent( id ) || !pPlayer->getEvent( id )->acceptsReturn( scene ) )
            return failed( id, __LINE__ );
          events.handleReturnEventScene( *pPlayer, id, scene, 0, 1, { 1 } );
        }
        auto first = 255u;
        for( const auto& todo : row->data().QuestTodo )
        {
          if( todo.TodoSequence && todo.TodoSequence < first )
            first = todo.TodoSequence;
        }
        if( quest.getSeq() != first )
          return failed( id, __LINE__ );
      }
      recordCoverage( id, Coverage::Interaction );
      ++tested;
    }
  }

  for( const auto& [ range, zone ] : std::initializer_list< std::pair< uint32_t, uint16_t > >{
         { 5049372, 137 }, { 4087066, 210 }, { 4107979, 131 }, { 4146949, 198 }, { 4169071, 129 },
         { 4103402, 128 }, { 4102790, 128 }, { 4103399, 128 }, { 4102803, 132 },
         { 4103382, 132 }, { 4103392, 132 }, { 4102780, 130 }, { 4103339, 130 }, { 4103351, 130 } } )
  {
    auto info = cache.getPopRangeInfo( range );
    if( !info || info->m_territoryTypeId != zone )
      return failed( range, __LINE__ );
  }

  auto pPlayer = Entity::make_Player();
  pPlayer->setId( 0x1000000a );
  auto& quest = pPlayer->getQuestByIndex( 0 );
  auto speak = [ & ]( uint32_t id, uint32_t actor, uint16_t scene, uint32_t answer ) {
    events.eventStart( *pPlayer, actor, id, Event::EventHandler::Talk, 0, 0 );
    scripts.getScript< ScriptAPI::QuestScript >( id )->onTalk( quest, *pPlayer, actor );
    if( !pPlayer->getEvent( id ) || !pPlayer->getEvent( id )->acceptsReturn( scene ) )
      return false;
    events.handleReturnEventScene( *pPlayer, id, scene, 0, 1, { answer } );
    return true;
  };

  // Bird's-eye View opens the item prompt on talk. Only using the item at
  // a new site spends a charge, and the fourth site unlocks the report.
  auto survey = scripts.getScript< ScriptAPI::QuestScript >( 66388 );
  quest = Quest( static_cast< uint16_t >( 66388 ), 2, 0 );
  quest.setUI8CL( 4 );
  if( !speak( 66388, 2002064, 10, 0 ) || quest.getUI8CL() != 4 )
    return failed( 66388, __LINE__ );
  survey->onEventItem( quest, *pPlayer, 2002064 );
  survey->onEventItem( quest, *pPlayer, 2002064 );
  if( quest.getUI8AH() != 1 || quest.getUI8CL() != 3 )
    return failed( 66388, __LINE__ );
  survey->onEventItem( quest, *pPlayer, 2002677 );
  survey->onEventItem( quest, *pPlayer, 2002066 );
  if( quest.getSeq() != 2 || quest.getUI8CL() != 1 )
    return failed( 66388, __LINE__ );
  survey->onEventItem( quest, *pPlayer, 2002065 );
  if( quest.getSeq() != 3 || quest.getUI8CL() )
    return failed( 66388, __LINE__ );

  // A Sight to Behold requires /lookout at the vista in Old Gridania.
  auto vista = scripts.getScript< ScriptAPI::QuestScript >( 65698 );
  quest = Quest( static_cast< uint16_t >( 65698 ), 3, 0 );
  pPlayer->setTerritoryTypeId( 133 );
  events.eventStart( *pPlayer, pPlayer->getId(), 65698, Event::EventHandler::Emote, 0, 22 );
  vista->onEmote( quest, 0, 22, *pPlayer );
  pPlayer->setPos( { -150.987f, 4.f, -28.9235f }, false );
  vista->onEmote( quest, 0, 11, *pPlayer );
  if( pPlayer->getEvent( 65698 )->acceptsReturn( 7 ) )
    return failed( 65698, __LINE__ );
  vista->onEmote( quest, 0, 22, *pPlayer );
  if( !pPlayer->getEvent( 65698 )->acceptsReturn( 7 ) )
    return failed( 65698, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 65698, 7, 0, 0, {} );
  if( quest.getSeq() != 255 )
    return failed( 65698, __LINE__ );

  // The checkpoint warns a visible Rogue. While hidden all three listening
  // spots are required, in any order.
  auto stealth = scripts.getScript< ScriptAPI::QuestScript >( 65662 );
  quest = Quest( static_cast< uint16_t >( 65662 ), 4, 0 );
  auto listen = [ & ]( uint32_t range, uint16_t scene ) {
    events.eventStart( *pPlayer, pPlayer->getId(), 65662, Event::EventHandler::WithinRange, 1, range );
    stealth->onWithinRange( quest, *pPlayer, 65662, range, 0, 0, 0 );
    auto event = pPlayer->getEvent( 65662 );
    if( !event || !event->acceptsReturn( scene ) )
      return false;
    events.handleReturnEventScene( *pPlayer, 65662, scene, 0, 0, {} );
    return true;
  };
  if( !listen( 5102250, 9 ) || quest.getBitFlag8( 1 ) )
    return failed( 65662, __LINE__ );
  // Applying a status recalculates stats from equipped items and class level.
  pPlayer->initInventory();
  pPlayer->setClassJob( Common::ClassJob::Rogue );
  pPlayer->setLevel( 10 );
  pPlayer->addStatusEffect( StatusEffect::make_StatusEffect( 1108, pPlayer, pPlayer, 18000, 3000 ) );
  if( !listen( 5098053, 7 ) || !listen( 5102250, 6 ) || quest.getSeq() != 4 ||
      !listen( 5098095, 8 ) || quest.getSeq() != 5 )
    return failed( 65662, __LINE__ );

  pPlayer->removeSingleStatusEffectById( 1108 );

  // Survey Says permits any order, with just one answer per resident.
  quest = Quest( static_cast< uint16_t >( 66360 ), 1, 0 );
  if( !speak( 66360, 1006292, 4, 1 ) || !quest.getBitFlag8( 3 ) || quest.getUI8AH() != 1 )
    return failed( 66360, __LINE__ );
  scripts.getScript< ScriptAPI::QuestScript >( 66360 )->onTalk( quest, *pPlayer, 1006292 );
  if( pPlayer->getEvent( 66360 ) || !speak( 66360, 1006290, 2, 1 ) || quest.getUI8AH() != 2 ||
      !speak( 66360, 1006291, 3, 1 ) || quest.getSeq() != 255 || quest.getUI8AH() )
    return failed( 66360, __LINE__ );

  // Scent of Cinnamon transfers both sacks together and replaces them with cookies.
  for( bool esmourFirst : { false, true } )
  {
    quest = Quest( static_cast< uint16_t >( 66411 ), 1, 0 );
    if( !speak( 66411, esmourFirst ? 1003946 : 1004575, esmourFirst ? 2 : 3, 1 ) ||
        ( quest.getUI8BL() != 0 ) != esmourFirst || ( quest.getUI8CH() != 0 ) == esmourFirst ||
        !speak( 66411, esmourFirst ? 1004575 : 1003946, esmourFirst ? 3 : 2, 1 ) ||
        quest.getSeq() != 2 || !speak( 66411, 1004506, 4, 0 ) ||
        quest.getUI8BH() != 1 || quest.getUI8BL() != 1 || quest.getUI8CH() )
      return failed( 66411, __LINE__ );
  }
  if( !speak( 66411, 1004506, 4, 1 ) )
    return failed( 66411, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 66411, 5, 0, 0, {} );
  if( quest.getSeq() != 3 || !quest.getUI8BH() || quest.getUI8BL() || quest.getUI8CH() ||
      !speak( 66411, 1006355, 6, 1 ) )
    return failed( 66411, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 66411, 7, 0, 0, {} );
  if( quest.getSeq() != 255 || quest.getUI8BH() )
    return failed( 66411, __LINE__ );

  // Two distinct guards must die before the rescue interaction. The range
  // stays active until both are credited, including after a retry.
  auto springs = territories.getTerritoryByTypeId( 146 );
  if( !springs )
    return failed( 66359, __LINE__ );
  auto rescue = scripts.getScript< ScriptAPI::QuestScript >( 66359 );
  quest = Quest( static_cast< uint16_t >( 66359 ), 1, 0 );
  for( uint32_t layout : { 4293202, 4293203 } )
  {
    auto guard = springs->createBNpcFromLayoutIdNoPush( layout, 0, Common::BNpcType::Enemy, pPlayer->getId() );
    if( !guard )
      return failed( 66359, __LINE__ );
    rescue->onBNpcKill( quest, *guard, *pPlayer );
    rescue->onBNpcKill( quest, *guard, *pPlayer );
    if( quest.getSeq() != 1 || quest.getUI8AL() != layout - 4293201 )
      return failed( 66359, __LINE__ );
  }

  // Collect five corks from the actual Wineport spawn and keep them on cancellation.
  auto wineport = territories.getTerritoryByTypeId( 137 );
  if( !wineport )
    return failed( 66378, __LINE__ );
  auto cork = wineport->createBNpcFromLayoutIdNoPush( 3967248, 0, Common::BNpcType::Enemy );
  if( !cork )
    return failed( 66378, __LINE__ );
  auto gather = scripts.getScript< ScriptAPI::QuestScript >( 66378 );
  quest = Quest( static_cast< uint16_t >( 66378 ), 1, 0 );
  for( uint8_t count = 1; count <= 5; ++count )
  {
    gather->onBNpcKill( quest, *cork, *pPlayer );
    if( quest.getUI8BH() != count || quest.getSeq() != ( count == 5 ? 255 : 1 ) )
      return failed( 66378, __LINE__ );
  }
  if( !speak( 66378, 1006306, 2, 0 ) || quest.getUI8BH() != 5 || quest.getSeq() != 255 )
    return failed( 66378, __LINE__ );

  // Riddle choices survive repeated clues and only the matching location
  // and emote for the original Grand Company may advance the journal.
  pPlayer->updateQuestsCompleted( static_cast< uint16_t >( 66216 ) );
  quest = Quest( static_cast< uint16_t >( 66973 ), 1, 0 );
  if( !speak( 66973, 1008962, 2, 0 ) || quest.getSeq() != 2 || !quest.getUI8BH() ||
      !speak( 66973, 1008961, 8, 0 ) || quest.getSeq() != 3 || !quest.getUI8CL() || quest.getUI8CL() > 3 )
    return failed( 66973, __LINE__ );
  const auto clue = quest.getUI8CL();
  if( !speak( 66973, 2004132, 34, 0 ) || quest.getUI8CL() != clue || quest.getSeq() != 3 )
    return failed( 66973, __LINE__ );
  auto riddle = scripts.getScript< ScriptAPI::QuestScript >( 66973 );
  riddle->onTalk( quest, *pPlayer, 2004109 );
  if( pPlayer->getEvent( 66973 ) )
    return failed( 66973, __LINE__ );
  quest.setUI8CL( 2 );
  if( !speak( 66973, 2004110, 19, 0 ) || !pPlayer->getEvent( 66973 ) || !pPlayer->getEvent( 66973 )->acceptsReturn( 20 ) )
    return failed( 66973, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 66973, 20, 0, 0, {} );
  if( quest.getSeq() != 4 || !speak( 66973, 1008961, 36, 0 ) || quest.getSeq() != 5 )
    return failed( 66973, __LINE__ );
  quest.setUI8CL( 1 );
  riddle->onEmote( quest, 2004120, 11, *pPlayer );
  if( pPlayer->getEvent( 66973 ) )
    return failed( 66973, __LINE__ );
  events.eventStart( *pPlayer, 2004120, 66973, Event::EventHandler::Nest, 0, 0 );
  riddle->onEmote( quest, 2004120, 34, *pPlayer );
  events.handleReturnEventScene( *pPlayer, 66973, 39, 0, 0, {} );
  if( quest.getSeq() != 6 )
    return failed( 66973, __LINE__ );

  // Only a credited follow-up FATE supplies the brickman. Replaying a
  // result must not duplicate the event item or close the quest.
  const auto& playerEvents = Common::Service< WorldServer >::ref().playerEvents();
  for( uint32_t fate : { 661, 667, 669, 671, 673, 675, 677 } )
  {
    quest = Quest( static_cast< uint16_t >( 66824 ), 2, 0 );
    playerEvents.fateCredited.publish( { *pPlayer, 660 } );
    if( quest.getSeq() != 2 || quest.getUI8BH() )
      return failed( 66824, __LINE__ );
    playerEvents.fateCredited.publish( { *pPlayer, fate } );
    playerEvents.fateCredited.publish( { *pPlayer, fate } );
    if( quest.getSeq() != 255 || quest.getUI8BH() != 1 )
      return failed( 66824, __LINE__ );
  }

  // Check every link from Legacy of Allag through But I Hardly Noah.
  uint32_t previous = 66735;
  for( uint32_t id : { 66736, 66737, 66738, 66739, 67010, 66030, 66031, 66033 } )
  {
    auto row = exd.getRow< Excel::Quest >( id );
    if( !row || row->data().PrevQuest[ 0 ] != previous || !scripts.getScript< ScriptAPI::QuestScript >( id ) )
      return failed( id, __LINE__ );
    previous = id;
  }

  struct DutyGate
  {
    uint32_t questId, content;
    uint8_t seq, next;
    uint16_t destination;
  };
  const DutyGate gates[] = {
    { 65630, 28, 3, 4, 138 }, { 65966, 29, 3, 255, 0 }, { 65967, 30, 3, 255, 0 },
    { 67061, 25, 3, 255, 0 }, { 67062, 23, 3, 255, 0 }, { 65632, 26, 3, 4, 146 },
    { 65969, 20027, 2, 255, 0 }, { 66844, 20013, 2, 255, 156 }, { 67060, 24, 3, 255, 0 },
    { 66854, 20021, 6, 7, 155 }, { 65740, 20026, 4, 5, 0 }, { 66038, 20030, 4, 5, 153 },
    { 66738, 30001, 2, 3, 156 }, { 67010, 30011, 4, 5, 156 }, { 66030, 30020, 3, 4, 156 },
    { 66731, 20010, 2, 3, 155 }, { 66732, 20009, 3, 4, 180 }, { 66733, 20008, 3, 4, 146 },
    { 67066, 20023, 3, 255, 0 }, { 65626, 20025, 3, 4, 0 }
  };
  for( const auto& gate : gates )
  {
    auto subject = Entity::make_Player();
    subject->setId( 0x1000000b );
    auto& active = subject->getQuestByIndex( 0 );
    active = Quest( static_cast< uint16_t >( gate.questId ), gate.seq - 1, 0 );
    auto& progress = subject->getDutyProgress();
    progress.restore( *subject );
    if( progress.isUnlocked( gate.content ) || progress.complete( *subject, gate.content ) )
      return failed( gate.questId, __LINE__ );
    active.setSeq( gate.seq );
    subject->updateQuest( active );
    if( !progress.isUnlocked( gate.content ) || !progress.complete( *subject, gate.content ) ||
        ( gate.questId == 67062 && active.getUI8BH() != 1 ) ||
        active.getSeq() != gate.next || progress.complete( *subject, gate.content ) ||
        ( gate.destination && subject->getPrevTerritoryTypeId() != gate.destination ) )
      return failed( gate.questId, __LINE__ );
  }

  for( uint32_t id : { 66034, 66845 } )
  {
    const bool raid = id == 66034;
    const uint32_t first = raid ? 30001 : 20010;
    const uint32_t second = raid ? 30011 : 20009;
    const uint32_t third = raid ? 30020 : 20008;
    auto subject = Entity::make_Player();
    subject->setId( 0x1000000b );
    auto& progress = subject->getDutyProgress();
    for( auto content : { first, second, third } )
    {
      progress.unlock( *subject, content );
      progress.complete( *subject, content );
    }
    auto& active = subject->getQuestByIndex( 0 );
    active = Quest( static_cast< uint16_t >( id ), 1, 0 );
    progress.restore( *subject );
    progress.complete( *subject, third );
    progress.complete( *subject, third );
    progress.complete( *subject, first );
    if( active.getSeq() != 1 || !active.getUI8CH() || active.getUI8CL() || !active.getUI8DH() ||
        ( !raid && ( !active.getUI8BL() || !active.getUI8BH() || active.getUI8AL() ) ) )
      return failed( id, __LINE__ );
    progress.complete( *subject, second );
    if( active.getSeq() != 255 || !active.getUI8BH() || !active.getUI8BL() || !active.getUI8CH() ||
        active.getUI8CL() || active.getUI8DH() )
      return failed( id, __LINE__ );
  }

  // Both Hildibrand FATE objectives ignore unrelated and duplicate credits.
  for( const auto& [ id, fate ] : std::initializer_list< std::pair< uint32_t, uint32_t > >{
         { 66740, 555 }, { 66976, 336 } } )
  {
    quest = Quest( static_cast< uint16_t >( id ), 2, 0 );
    playerEvents.fateCredited.publish( { *pPlayer, fate + 1 } );
    if( quest.getSeq() != 2 || quest.getUI8BH() )
      return failed( id, __LINE__ );
    playerEvents.fateCredited.publish( { *pPlayer, fate } );
    playerEvents.fateCredited.publish( { *pPlayer, fate } );
    if( quest.getSeq() != 3 || quest.getUI8BH() != 1 )
      return failed( id, __LINE__ );
  }

  // Each tribe's FATE delivery ignores other FATEs and grants only its quest item.
  {
    struct FateReward
    {
      uint32_t questId, fate, item;
    };
    const FateReward fateRewards[] = {
      { 66781, 557, 7001 }, { 66872, 586, 7797 }, { 66900, 597, 7802 },
      { 66908, 700, 7803 }, { 66915, 572, 7798 }, { 66932, 574, 7804 },
      { 66945, 575, 7805 }, { 66800, 691, 7002 }, { 66820, 692, 7003 },
    };
    for( const auto& reward : fateRewards )
    {
      auto route = scripts.getScript< ScriptAPI::QuestScript >( reward.questId );
      if( !route || !exd.getRow< Excel::Item >( reward.item ) ||
          TribalFate::delivery( reward.questId ).proof( 255, reward.fate + 1 ) ||
          TribalFate::delivery( reward.questId ).proof( 0, reward.fate ) ||
          TribalFate::delivery( reward.questId ).proof( 255, reward.fate ) != reward.item )
        return failed( reward.questId, __LINE__ );
    }
  }

  // Verify the actual quest layouts, including every member of each ambush.
  struct Ambush
  {
    uint32_t id;
    uint16_t territory;
    uint8_t seq, next;
    std::vector< uint32_t > enemies;
  };
  const Ambush ambushes[] = {
    { 66756, 146, 3, 4, { 4508674, 4508675, 4508676 } },
    { 66757, 146, 4, 5, { 4508701 } },
    { 66792, 152, 3, 4, { 4549562 } },
    { 66858, 180, 6, 7, { 4676671, 4676672 } },
    { 66859, 180, 3, 4, { 4676674, 4676675, 4676676 } },
    { 66819, 152, 1, 2, { 4589571 } },
    { 66880, 180, 2, 255, { 4635336 } },
    { 66870, 180, 2, 3, { 4635165 } },
    { 66909, 180, 3, 4, { 4663725 } },
    { 66909, 180, 6, 7, { 4663728 } },
    { 66818, 152, 1, 2, { 4551558, 4551929 } },
    { 66754, 146, 1, 2, { 4507096, 4507097, 4507098 } },
    { 66911, 138, 2, 3, { 4635610, 4635611, 4635612 } },
    { 65569, 148, 7, 8, { 5017737, 5017738, 5017739, 5017742 } },
    { 65572, 141, 7, 255, { 4999698, 4999699, 4999700 } },
    { 65777, 135, 4, 255, { 5072116, 5072118, 5072120 } },
    { 65779, 139, 4, 5, { 5120307, 5120308 } },
    { 67021, 141, 4, 5, { 4745301 } },
    { 67106, 152, 4, 255, { 4979162, 4979163, 4979164, 4979165, 4979166 } },
    { 67107, 180, 2, 2, { 4950423, 4950424, 4950425 } },
    { 67110, 153, 2, 3, { 5101553, 5101554 } },
    { 67110, 153, 8, 9, { 5101566, 5101567, 5101568 } },
    { 67111, 154, 2, 3, { 5097997, 5097998 } },
    { 67112, 145, 5, 6, { 5102094, 5102095 } }
  };
  for( const auto& group : ambushes )
  {
    auto area = territories.getTerritoryByTypeId( group.territory );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( group.id );
    quest = Quest( static_cast< uint16_t >( group.id ), group.seq, 0 );
    for( auto layout : group.enemies )
    {
      auto mob = area ? area->createBNpcFromLayoutIdNoPush( layout, 0, Common::BNpcType::Enemy, pPlayer->getId() ) : nullptr;
      if( !mob || !mob->isAlive() || quest.getSeq() != group.seq )
        return failed( group.id, __LINE__ );
      route->onBNpcKill( quest, *mob, *pPlayer );
      route->onBNpcKill( quest, *mob, *pPlayer );
    }
    if( quest.getSeq() != group.next || ( group.id == 67107 && quest.getUI8AL() != 3 ) )
      return failed( group.id, __LINE__ );
  }

  // Sheep to the Slaughter grants paired drops and consumes both at each delivery.
  auto highlands = territories.getTerritoryByTypeId( 155 );
  auto sheep = highlands ? highlands->createBNpcFromLayoutIdNoPush( 4297008, 0, Common::BNpcType::Enemy ) : nullptr;
  if( !sheep )
    return failed( 66429, __LINE__ );
  auto slaughter = scripts.getScript< ScriptAPI::QuestScript >( 66429 );
  quest = Quest( static_cast< uint16_t >( 66429 ), 1, 0 );
  for( uint8_t count = 1; count <= 6; ++count )
  {
    slaughter->onBNpcKill( quest, *sheep, *pPlayer );
    if( count < 6 && ( quest.getUI8BH() != 2 * count || quest.getUI8BL() != 2 * count ) )
      return failed( 66429, __LINE__ );
  }
  if( quest.getSeq() != 2 || quest.getUI8CL() != 12 || quest.getUI8DH() != 12 ||
      !speak( 66429, 1006388, 2, 0 ) || quest.getUI8CL() != 12 || quest.getUI8DH() != 12 ||
      !speak( 66429, 1006388, 2, 1 ) )
    return failed( 66429, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 66429, 3, 0, 0, {} );
  if( quest.getSeq() != 2 || quest.getUI8CL() != 9 || quest.getUI8DH() != 9 )
    return failed( 66429, __LINE__ );

  // Legacy of Allag uses two independent crystal pairs, separated by a trade.
  for( bool reverse : { false, true } )
  {
    quest = Quest( static_cast< uint16_t >( 66735 ), 3, 0 );
    auto credit = [ & ]( uint32_t fate ) {
      playerEvents.fateCredited.publish( { *pPlayer, fate } );
    };
    credit( 508 );
    credit( reverse ? 578 : 599 );
    credit( reverse ? 578 : 599 );
    if( quest.getSeq() != 3 || quest.getUI8BL() + quest.getUI8CH() != 1 )
      return failed( 66735, __LINE__ );
    credit( reverse ? 599 : 578 );
    if( quest.getSeq() != 4 || quest.getUI8BH() != 1 || quest.getUI8BL() != 1 ||
        !speak( 66735, 1006725, 7, 0 ) || quest.getSeq() != 4 ||
        !speak( 66735, 1006725, 7, 1 ) )
      return failed( 66735, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66735, 8, 0, 0, {} );
    if( quest.getSeq() != 5 || quest.getUI8BH() || quest.getUI8BL() )
      return failed( 66735, __LINE__ );
    credit( 599 );
    credit( reverse ? 508 : 558 );
    credit( reverse ? 508 : 558 );
    if( quest.getSeq() != 5 || quest.getUI8BL() + quest.getUI8CH() != 1 )
      return failed( 66735, __LINE__ );
    credit( reverse ? 558 : 508 );
    if( quest.getSeq() != 255 || quest.getUI8BH() != 1 || quest.getUI8BL() != 1 ||
        !speak( 66735, 1006725, 9, 0 ) || quest.getSeq() != 255 )
      return failed( 66735, __LINE__ );
  }

  // Verify kill credit against real zone layouts, including mixed enemy groups.
  struct HuntCase
  {
    uint32_t questId;
    uint16_t area;
    uint8_t sequence;
    uint8_t goal;
    bool drops;
    std::vector< uint32_t > layouts;
  };
  const HuntCase hunts[] = {
    { 66435, 155, 1, 4, true, { 4296962 } },
    { 66436, 155, 1, 4, false, { 4298871 } },
    { 66466, 155, 1, 5, false, { 4299208 } },
    { 66468, 155, 1, 4, true, { 4299227 } },
    { 66483, 155, 1, 3, false, { 4299242 } },
    { 66494, 145, 1, 5, true, { 4018565 } },
    { 66500, 138, 1, 5, false, { 4321475 } },
    { 66528, 156, 1, 3, false, { 4295702 } },
    { 66534, 156, 1, 5, true, { 4295505 } },
    { 66565, 138, 1, 5, false, { 4125247, 4125250, 4125248 } },
    { 66566, 138, 1, 4, false, { 4114593, 4114591, 4114578 } },
    { 66568, 138, 2, 2, false, { 4114576 } },
    { 66569, 138, 1, 8, true, { 4125231 } },
    { 66570, 138, 1, 8, true, { 4125231 } }
  };
  for( const auto& check : hunts )
  {
    auto area = territories.getTerritoryByTypeId( check.area );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( check.questId );
    if( !area || !route )
      return failed( check.questId, __LINE__ );
    quest = Quest( static_cast< uint16_t >( check.questId ), check.sequence, 0 );
    for( uint8_t kill = 0; kill < check.goal; ++kill )
    {
      auto layout = check.layouts[ kill % check.layouts.size() ];
      auto mob = area->createBNpcFromLayoutIdNoPush( layout, 0, Common::BNpcType::Enemy );
      if( !mob || quest.getSeq() != check.sequence || quest.getUI8AL() != kill ||
          ( check.drops && quest.getUI8BH() != kill ) )
        return failed( check.questId, __LINE__ );
      route->onBNpcKill( quest, *mob, *pPlayer );
    }
    if( quest.getSeq() != 255 || quest.getUI8BH() != ( check.drops ? check.goal : 0 ) )
      return failed( check.questId, __LINE__ );
  }

  // Reyner must receive the letter before the duty can be offered.
  quest = Quest( static_cast< uint16_t >( 66080 ), 1, 0 );
  quest.setUI8BH( 1 );
  if( !speak( 66080, 1003282, 2, 0 ) || quest.getSeq() != 1 || !quest.getUI8BH() ||
      !speak( 66080, 1003282, 2, 1 ) || !pPlayer->getEvent( 66080 ) || !pPlayer->getEvent( 66080 )->acceptsReturn( 3 ) )
    return failed( 66080, __LINE__ );
  events.handleReturnEventScene( *pPlayer, 66080, 3, 0, 0, {} );
  if( quest.getSeq() != 2 || quest.getUI8BH() || !speak( 66080, 1003283, 4, 0 ) || quest.getSeq() != 2 )
    return failed( 66080, __LINE__ );

  // Throw at Duvicauroix first, then at the snowman three times.
  auto snowballs = scripts.getScript< ScriptAPI::QuestScript >( 66847 );
  quest = Quest( static_cast< uint16_t >( 66847 ), 1, 0 );
  snowballs->onEmote( quest, 2003306, 85, *pPlayer );
  snowballs->onEmote( quest, 1006385, 12, *pPlayer );
  if( pPlayer->getEvent( 66847 ) || quest.getSeq() != 1 )
    return failed( 66847, __LINE__ );
  for( uint8_t seq = 1; seq <= 4; ++seq )
  {
    const uint32_t target = seq == 1 ? 1006385 : 2003306;
    events.eventStart( *pPlayer, target, 66847, Event::EventHandler::Nest, 0, 0 );
    snowballs->onEmote( quest, target, 85 + ( seq - 1 ) % 3, *pPlayer );
    events.handleReturnEventScene( *pPlayer, 66847, seq == 1 ? 3 : seq * 5 - 4, 0, 0, {} );
    if( quest.getSeq() != ( seq == 4 ? 255 : seq + 1 ) )
      return failed( 66847, __LINE__ );
  }

  // One emote per worker. Repeating an emote must not fill another worker's slot.
  const uint32_t emoteId = 65762;
  auto script = scripts.getScript< ScriptAPI::QuestScript >( emoteId );
  quest = Quest( static_cast< uint16_t >( emoteId ), 1, 0 );
  script->onEmote( quest, 1003681, 11, *pPlayer );
  if( pPlayer->getEvent( emoteId ) || quest.getUI8AL() )
    return failed( emoteId, __LINE__ );
  for( uint8_t i = 1; i <= 4; ++i )
  {
    constexpr uint16_t departures[] = { 100, 98, 96, 94 };
    const auto scene = departures[ i - 1 ];
    events.eventStart( *pPlayer, 1003680 + i, emoteId, Event::EventHandler::Nest, 0, 0 );
    script->onEmote( quest, 1003680 + i, 12, *pPlayer );
    if( !pPlayer->getEvent( emoteId ) || !pPlayer->getEvent( emoteId )->acceptsReturn( scene ) )
      return failed( emoteId, __LINE__ );
    if( i == 1 )
    {
      // Interrupting the pending scene must leave the worker retryable.
      events.handleReturnEventScene( *pPlayer, emoteId, scene, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
      if( pPlayer->getEvent( emoteId ) || quest.getUI8AL() || quest.getBitFlag8( i ) )
        return failed( emoteId, __LINE__ );
      events.eventStart( *pPlayer, 1003680 + i, emoteId, Event::EventHandler::Nest, 0, 0 );
      script->onEmote( quest, 1003680 + i, 12, *pPlayer );
      if( !pPlayer->getEvent( emoteId ) || !pPlayer->getEvent( emoteId )->acceptsReturn( scene ) )
        return failed( emoteId, __LINE__ );
    }
    events.handleReturnEventScene( *pPlayer, emoteId, scene, 0, 0, {} );
    script->onEmote( quest, 1003680 + i, 12, *pPlayer );
    if( i < 4 && ( !quest.getBitFlag8( i ) || quest.getUI8AL() != i || pPlayer->getEvent( emoteId ) ) )
      return failed( emoteId, __LINE__ );
  }
  if( quest.getSeq() != 255 || quest.getUI8AL() || quest.getBitFlag8( 1 ) )
    return failed( emoteId, __LINE__ );

  // A Sheepish Request counts four kills. Another player's private spawn is ineligible.
  auto zone = territories.getTerritoryByTypeId( 134 );
  if( !zone )
    return failed( 65652, __LINE__ );
  auto enemy = zone->createBNpcFromLayoutIdNoPush( 3929379, 0, Common::BNpcType::Enemy );
  if( !enemy || enemy->getBNpcBaseId() != 338 )
    return failed( 65652, __LINE__ );
  quest = Quest( static_cast< uint16_t >( 65652 ), 1, 0 );
  if( !speak( 65652, 1003603, 2, 0 ) || quest.getSeq() != 2 )
    return failed( 65652, __LINE__ );
  auto hunt = scripts.getScript< ScriptAPI::QuestScript >( 65652 );
  enemy->setTriggerOwnerId( pPlayer->getId() + 1 );
  hunt->onBNpcKill( quest, *enemy, *pPlayer );
  if( quest.getUI8AL() )
    return failed( 65652, __LINE__ );
  enemy->setTriggerOwnerId( 0 );
  for( uint8_t i = 0; i < 4; ++i )
    hunt->onBNpcKill( quest, *enemy, *pPlayer );
  if( quest.getSeq() != 255 || quest.getUI8BH() != 4 || !speak( 65652, 1000959, 3, 0 ) || quest.getSeq() != 255 )
    return failed( 65652, __LINE__ );

  // Burning Up the Quarter Malm requires three Snap Punch hits on Qiqirn.
  zone = territories.getTerritoryByTypeId( 148 );
  if( !zone )
    return failed( 66091, __LINE__ );
  auto pQiqirn = zone->createBNpcFromLayoutIdNoPush( 1411238, 0, Common::BNpcType::Enemy );
  if( !pQiqirn || pQiqirn->getBNpcBaseId() != 771 )
    return failed( 66091, __LINE__ );

  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  auto hit = [&]( uint32_t actionId, const Entity::BNpcPtr& pTarget ) {
    Action::Action action( pPlayer, actionId, 0 );
    action.getHitCharas().push_back( pTarget );
    scriptMgr.onAfterBuildEffect( action );
  };
  for( uint32_t id : { 66091, 66234 } )
  {
    quest = Quest( static_cast< uint16_t >( id ), 3, 0 );
    hit( 53, pQiqirn );
    hit( 56, enemy );
    pQiqirn->setTriggerOwnerId( pPlayer->getId() + 1 );
    hit( 56, pQiqirn );
    pQiqirn->setTriggerOwnerId( 0 );
    if( quest.getSeq() != 3 || quest.getUI8BH() )
      return failed( id, __LINE__ );
    hit( 56, pQiqirn );
    hit( 56, pQiqirn );
    if( quest.getSeq() != 3 || quest.getUI8BH() != 2 )
      return failed( id, __LINE__ );
    hit( 56, pQiqirn );
    if( quest.getSeq() != 255 )
      return failed( id, __LINE__ );
  }

  // Use only the temporary trade window. Inspection keeps the sample and
  // a rejected stack must never consume the player's materials.
  {
    auto trade = [ & ]( uint32_t id, uint32_t actor, uint16_t scene ) {
      if( !speak( id, actor, scene, 1 ) || !pPlayer->getEvent( id ) ||
          !pPlayer->getEvent( id )->acceptsReturn( scene + 1 ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, scene + 1, 0, 0, {} );
      return true;
    };
    quest = Quest( 66655 - 65536, 3, 0 );
    auto axe = std::make_shared< Item >( 1, 1810 );
    axe->setStackSize( 1 );
    axe->materia[ 0 ] = { 17, 2 };
    pPlayer->updateContainer( Common::HandIn, 0, axe );
    if( !trade( 66655, 1003075, 6 ) || quest.getSeq() != 3 || pPlayer->getItemAt( Common::HandIn, 0 ) != axe )
      return failed( 66655, __LINE__ );
    axe->materia[ 1 ] = { 17, 1 };
    if( !trade( 66655, 1003075, 6 ) || quest.getSeq() != 3 || pPlayer->getItemAt( Common::HandIn, 0 ) != axe )
      return failed( 66655, __LINE__ );
    pPlayer->updateContainer( Common::HandIn, 0, nullptr );

    quest = Quest( 65893 - 65536, 2, 0 );
    if( !ZodiacDuty::credit( quest, 13 ) || !ZodiacDuty::credit( quest, 20 ) ||
        !trade( 65893, 1010809, 4 ) || quest.getSeq() != 4 || quest.getUI8BL() || quest.getUI8CH() ||
        !ZodiacDuty::credit( quest, 27 ) || quest.getSeq() != 4 ||
        !ZodiacDuty::credit( quest, 21 ) || quest.getSeq() != 5 )
      return failed( 65893, __LINE__ );

    quest = Quest( static_cast< uint16_t >( 67023 ), 3, 0 );
    auto sample = std::make_shared< Item >( 1, 8129 );
    sample->setStackSize( 1 );
    pPlayer->updateContainer( Common::HandIn, 0, sample );
    if( !trade( 67023, 1009595, 10 ) || quest.getSeq() != 4 ||
        pPlayer->getItemAt( Common::HandIn, 0 ) != sample )
      return failed( 67023, __LINE__ );

    quest = Quest( static_cast< uint16_t >( 67027 ), 3, 0 );
    auto parts = std::make_shared< Item >( 2, 8132 );
    pPlayer->updateContainer( Common::HandIn, 0, parts );
    parts->setStackSize( 4 );
    if( !trade( 67027, 1003075, 8 ) || quest.getSeq() != 3 || pPlayer->getItemAt( Common::HandIn, 0 ) != parts )
      return failed( 67027, __LINE__ );
    parts->setHq( true );
    parts->setStackSize( 3 );
    if( !trade( 67027, 1003075, 8 ) || quest.getSeq() != 3 || pPlayer->getItemAt( Common::HandIn, 0 ) != parts )
      return failed( 67027, __LINE__ );
    pPlayer->updateContainer( Common::HandIn, 0, nullptr );
  }

  // Hot Cross Buns uses the event target's entity ID, not a map layout.
  {
    constexpr uint32_t id = 67052;
    auto area = territories.getTerritoryByTypeId( 155 );
    if( !area )
      area = territories.createTerritoryInstance( 155 );
    if( !area )
      return failed( id, __LINE__ );
    auto croc = area->createBNpcFromLayoutId( 4297346, 100, Common::BNpcType::Enemy, pPlayer->getId() + 1 );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( id );
    if( !croc || !route )
      return failed( id, __LINE__ );
    pPlayer->setTerritoryTypeId( 155 );
    pPlayer->setTerritoryId( area->getGuId() );
    const auto previous = pPlayer->getPos();
    pPlayer->setPos( croc->getPos(), false );
    quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
    quest.setUI8CL( 1 );
    auto shear = [ & ] {
      events.eventStart( *pPlayer, croc->getId(), id, Event::EventHandler::ActionResult, 0, 0 );
      route->onEventItem( quest, *pPlayer, 0 );
      events.checkEvent( *pPlayer, id );
      return pPlayer->getEvent( id ) && pPlayer->getEvent( id )->acceptsReturn( 4 );
    };
    if( shear() )
      return failed( id, __LINE__ );
    croc->setTriggerOwnerId( 0 );
    if( !shear() )
      return failed( id, __LINE__ );
    events.handleReturnEventScene( *pPlayer, id, 4, 0, 0, {} );
    if( quest.getSeq() != 1 || quest.getUI8CH() != 1 || shear() || !speak( id, 1006385, 2, 0 ) ||
        quest.getSeq() != 2 || quest.getUI8BH() != 1 || quest.getUI8BL() != 1 )
      return failed( id, __LINE__ );
    area->removeActor( croc );
    pPlayer->setPos( previous, false );
  }

  // Out of House and Home spawns one coblyn, then two more in either kill order.
  {
    constexpr uint32_t id = 65843;
    auto area = territories.getTerritoryByTypeId( 141 );
    if( !area )
      area = territories.createTerritoryInstance( 141 );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( id );
    if( !area || !route )
      return failed( id, __LINE__ );
    pPlayer->setTerritoryTypeId( 141 );
    pPlayer->setTerritoryId( area->getGuId() );
    pPlayer->setHp( 100 );
    auto personal = [ & ]( uint32_t layout ) {
      return area->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
    };
    auto lure = [ & ] {
      if( !speak( id, 2000268, 1, 0 ) )
        return false;
      events.eventStart( *pPlayer, 3505674, id, Event::EventHandler::ActionResult, 0, 0 );
      route->onEventItem( quest, *pPlayer, 2000268 );
      events.checkEvent( *pPlayer, id );
      if( !pPlayer->getEvent( id ) || !pPlayer->getEvent( id )->acceptsReturn( 2 ) )
        return false;
      events.handleReturnEventScene( *pPlayer, id, 2, 0, 0, {} );
      return !pPlayer->isOccupiedByEvent();
    };
    for( bool reverse : { false, true } )
    {
      quest = Quest( static_cast< uint16_t >( id ), 0, 0 );
      if( !speak( id, 1001447, 0, 1 ) || quest.getSeq() != 1 || quest.getUI8BH() != 1 || !lure() )
        return failed( id, __LINE__ );
      auto first = personal( 3785130 );
      if( !first || quest.getUI8AL() || personal( 3785131 ) || personal( 3785134 ) )
        return failed( id, __LINE__ );
      first->setTriggerOwnerId( pPlayer->getId() + 1 );
      route->onBNpcKill( quest, *first, *pPlayer );
      if( quest.getUI8AL() || personal( 3785131 ) || personal( 3785134 ) )
        return failed( id, __LINE__ );
      first->setTriggerOwnerId( pPlayer->getId() );
      route->onBNpcKill( quest, *first, *pPlayer );
      first->hateListClear();
      area->removeActor( first );
      if( quest.getUI8AL() != 1 || !personal( 3785131 ) || !personal( 3785134 ) )
        return failed( id, __LINE__ );

      std::array< uint32_t, 2 > adds = { 3785131, 3785134 };
      if( reverse )
        adds = { 3785134, 3785131 };
      uint8_t killed = 1;
      for( auto layout : adds )
      {
        auto mob = personal( layout );
        if( !mob )
          return failed( id, __LINE__ );
        route->onBNpcKill( quest, *mob, *pPlayer );
        route->onBNpcKill( quest, *mob, *pPlayer );
        mob->hateListClear();
        area->removeActor( mob );
        if( ++killed < 3 && quest.getUI8AL() != killed )
          return failed( id, __LINE__ );
      }
      if( quest.getSeq() != 255 || quest.getUI8BH() || !speak( id, 1001447, 13, 0 ) ||
          quest.getSeq() != 255 )
        return failed( id, __LINE__ );
    }

    // The old script hid the fissure and waited for an impossible fourth kill.
    quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
    quest.setBitFlag8( 1, true );
    quest.setUI8AL( 3 );
    Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
    if( quest.getSeq() != 255 || !speak( id, 1001447, 13, 0 ) )
      return failed( id, __LINE__ );
    quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
    quest.setBitFlag8( 1, true );
    quest.setUI8AL( 2 );
    Common::Service< Manager::QuestMgr >::ref().sendQuestsInfo( *pPlayer );
    if( quest.getSeq() != 1 || quest.getUI8AL() != 2 || quest.getUI8BH() != 1 || quest.getBitFlag8( 1 ) ||
        !lure() || personal( 3785130 ) || personal( 3785131 ) || !personal( 3785134 ) )
      return failed( id, __LINE__ );
    auto last = personal( 3785134 );
    route->onBNpcKill( quest, *last, *pPlayer );
    last->hateListClear();
    area->removeActor( last );
    if( quest.getSeq() != 255 )
      return failed( id, __LINE__ );
  }

  // Getting Your Bearings starts combat on entry. Only searching after the kill earns a bearing.
  {
    constexpr uint32_t id = 65764;
    auto area = territories.getTerritoryByTypeId( 140 );
    if( !area )
      area = territories.createTerritoryInstance( 140 );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( id );
    if( !area || !route )
      return failed( id, __LINE__ );
    pPlayer->setTerritoryTypeId( 140 );
    pPlayer->setTerritoryId( area->getGuId() );
    pPlayer->setHp( 100 );
    quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
    struct Site
    {
      uint32_t range, object, layout;
      uint16_t scene;
      uint8_t bit;
    };
    const Site sites[] = {
      { 4084766, 2001357, 3949797, 8, 3 },
      { 4084925, 2001276, 3923955, 2, 1 },
      { 4084894, 2001356, 3949791, 5, 2 },
    };
    uint8_t count = 0;
    for( const auto& site : sites )
    {
      events.eventStart( *pPlayer, pPlayer->getId(), id, Event::EventHandler::WithinRange, 0, site.range );
      route->onWithinRange( quest, *pPlayer, id, site.range, 0, 0, 0 );
      auto mob = area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() );
      if( !mob || mob->getQuestTriggerId() != site.range || !pPlayer->getEvent( id ) ||
          !pPlayer->getEvent( id )->acceptsReturn( site.scene ) )
        return failed( id, __LINE__ );
      if( site.layout == 3949791 )
      {
        auto navi = area->getNaviProvider();
        if( !navi || !navi->isAgentNavigable( mob->getAgentId() ) )
          return failed( id, __LINE__ );
        const Common::Vector3 center{ -118.355f, 56.3261f, 411.165f };
        const Common::Vector3 approach{ -119.f, 55.0456f, 409.f };
        auto withinCenter = [ & ]( const Common::Vector3& pos ) {
          const float dx = pos.x - center.x;
          const float dz = pos.z - center.z;
          return dx * dx + dz * dz <= 3.21f * 3.21f;
        };
        const auto agent = navi->getAgentPos( mob->getAgentId() );
        const auto home = mob->getSpawnPos();
        if( !withinCenter( agent ) || !withinCenter( home ) ||
            !navi->visible( approach, agent ) || !navi->visible( approach, home ) ||
            !navi->isPointReachable( approach, agent ) || !navi->isPointReachable( approach, home ) )
          return failed( id, __LINE__ );
      }
      events.handleReturnEventScene( *pPlayer, id, site.scene, 0, 0, {} );
      if( pPlayer->getEvent( id ) || pPlayer->isOccupiedByEvent() )
        return failed( id, __LINE__ );

      mob->setTriggerOwnerId( pPlayer->getId() + 1 );
      route->onBNpcKill( quest, *mob, *pPlayer );
      if( !speak( id, site.object, site.scene + 1, 0 ) || pPlayer->getCurrentAction() )
        return failed( id, __LINE__ );
      mob->setTriggerOwnerId( pPlayer->getId() );
      route->onBNpcKill( quest, *mob, *pPlayer );
      mob->hateListClear();
      area->removeActor( mob );
      if( quest.getUI8AH() != count || quest.getBitFlag8( site.bit ) ||
          quest.getUI8AL() != ( count >= 1 ) || quest.getUI8BH() != ( count == 2 ) || quest.getUI8BL() != 1 )
        return failed( id, __LINE__ );

      events.eventStart( *pPlayer, site.object, id, Event::EventHandler::Talk, 0, 0 );
      route->onTalk( quest, *pPlayer, site.object );
      auto action = pPlayer->getCurrentAction();
      if( !action )
        return failed( id, __LINE__ );
      action->execute();
      pPlayer->setCurrentAction( nullptr );
      route->onWithinRange( quest, *pPlayer, id, site.range, 0, 0, 0 );
      route->onTalk( quest, *pPlayer, site.object );
      if( pPlayer->getEvent( id ) || pPlayer->getCurrentAction() ||
          area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() ) )
        return failed( id, __LINE__ );
      if( ++count < 3 && ( quest.getSeq() != 1 || quest.getUI8AH() != count ||
                           quest.getUI8CH() != count || !quest.getBitFlag8( site.bit ) ) )
        return failed( id, __LINE__ );
    }
    if( quest.getSeq() != 255 || quest.getUI8BH() != 3 )
      return failed( id, __LINE__ );
  }

  // Search and Seizure guards all four sites. Clicking first recovers a missing guard.
  {
    constexpr uint32_t id = 65766;
    auto area = territories.getTerritoryByTypeId( 140 );
    if( !area )
      area = territories.createTerritoryInstance( 140 );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( id );
    if( !area || !route )
      return failed( id, __LINE__ );
    pPlayer->setTerritoryTypeId( 140 );
    pPlayer->setTerritoryId( area->getGuId() );
    pPlayer->setHp( 100 );
    quest = Quest( static_cast< uint16_t >( id ), 1, 0 );
    struct Site
    {
      uint32_t range, object, layout;
      uint16_t pop, locked;
      uint8_t bit;
      uint8_t ( World::Quest::*defeated )();
    };
    const Site sites[] = {
      { 4187344, 2001458, 4086833, 9, 10, 3, &World::Quest::getUI8BL },
      { 4187339, 2001456, 4086831, 3, 4, 1, &World::Quest::getUI8AL },
      { 4187347, 2001459, 4086834, 12, 13, 4, &World::Quest::getUI8CH },
      { 4187340, 2001457, 4086832, 6, 7, 2, &World::Quest::getUI8BH },
    };
    uint8_t count = 0;
    for( const auto& site : sites )
    {
      if( !count )
      {
        events.eventStart( *pPlayer, site.object, id, Event::EventHandler::Talk, 0, 0 );
        route->onTalk( quest, *pPlayer, site.object );
        auto mob = area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() );
        if( !mob || mob->getQuestTriggerId() != site.object || !pPlayer->getEvent( id ) ||
            !pPlayer->getEvent( id )->acceptsReturn( site.locked ) )
          return failed( id, __LINE__ );
        events.handleReturnEventScene( *pPlayer, id, site.locked, 0, 0, {} );
        mob->hateListClear();
        area->removeActor( mob );
        if( pPlayer->getEvent( id ) || pPlayer->isOccupiedByEvent() )
          return failed( id, __LINE__ );
      }
      events.eventStart( *pPlayer, pPlayer->getId(), id, Event::EventHandler::WithinRange, 0, site.range );
      route->onWithinRange( quest, *pPlayer, id, site.range, 0, 0, 0 );
      auto mob = area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() );
      if( !mob || mob->getQuestTriggerId() != site.range || !pPlayer->getEvent( id ) ||
          !pPlayer->getEvent( id )->acceptsReturn( site.pop ) )
        return failed( id, __LINE__ );
      events.handleReturnEventScene( *pPlayer, id, site.pop, 0, 0, {} );
      if( pPlayer->getEvent( id ) || pPlayer->isOccupiedByEvent() )
        return failed( id, __LINE__ );

      mob->setTriggerOwnerId( pPlayer->getId() + 1 );
      route->onBNpcKill( quest, *mob, *pPlayer );
      mob->setTriggerOwnerId( pPlayer->getId() );
      if( ( quest.*site.defeated )() || quest.getUI8AH() != count || quest.getUI8CL() != count ||
          !speak( id, site.object, site.locked, 0 ) || pPlayer->getEvent( id ) || pPlayer->isOccupiedByEvent() )
        return failed( id, __LINE__ );
      if( area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() ) != mob )
        return failed( id, __LINE__ );
      route->onBNpcKill( quest, *mob, *pPlayer );
      mob->hateListClear();
      area->removeActor( mob );
      if( !( quest.*site.defeated )() || quest.getBitFlag8( site.bit ) ||
          quest.getUI8AH() != count || quest.getUI8CL() != count )
        return failed( id, __LINE__ );

      events.eventStart( *pPlayer, site.object, id, Event::EventHandler::Talk, 0, 0 );
      route->onTalk( quest, *pPlayer, site.object );
      auto action = pPlayer->getCurrentAction();
      if( !action )
        return failed( id, __LINE__ );
      action->execute();
      pPlayer->setCurrentAction( nullptr );
      ++count;
      if( pPlayer->getEvent( id ) || pPlayer->getCurrentAction() ||
          pPlayer->isOccupiedByEvent() ||
          ( count < 4 && ( quest.getSeq() != 1 || quest.getUI8AH() != count ||
                           quest.getUI8CL() != count || !quest.getBitFlag8( site.bit ) ) ) )
        return failed( id, __LINE__ );
      route->onWithinRange( quest, *pPlayer, id, site.range, 0, 0, 0 );
      route->onTalk( quest, *pPlayer, site.object );
      if( pPlayer->getEvent( id ) || pPlayer->getCurrentAction() ||
          area->getActiveBNpcByLayoutIdAndTriggerOwner( site.layout, pPlayer->getId() ) )
        return failed( id, __LINE__ );
    }
    if( quest.getSeq() != 2 || quest.getUI8AH() || quest.getUI8CL() || quest.getUI8BH() != 4 )
      return failed( id, __LINE__ );
    Logger::info( "Search and Seizure guard ownership, four searches and event cleanup passed" );
  }

  auto ambushItem = [ & ]( uint32_t id, uint16_t territory, uint8_t sequence, uint32_t object,
                           uint16_t scene, uint32_t layout ) {
    auto area = territories.getTerritoryByTypeId( territory );
    if( !area )
      area = territories.createTerritoryInstance( territory );
    if( !area )
      return false;
    auto route = scripts.getScript< ScriptAPI::QuestScript >( id );
    pPlayer->setTerritoryTypeId( territory );
    pPlayer->setTerritoryId( area->getGuId() );
    pPlayer->setHp( 100 );
    quest = Quest( static_cast< uint16_t >( id ), sequence, 0 );
    quest.setUI8BH( 1 );
    events.eventStart( *pPlayer, object, id, Event::EventHandler::Talk, 0, 0 );
    route->onTalk( quest, *pPlayer, object );
    auto action = pPlayer->getCurrentAction();
    if( !action )
      return false;
    action->execute();
    pPlayer->setCurrentAction( nullptr );
    events.handleReturnEventScene( *pPlayer, id, scene, 0, 0, {} );
    auto mob = area->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
    if( !mob || mob->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
      return false;
    auto apply = [ & ] {
      events.eventStart( *pPlayer, mob->getId(), id, Event::EventHandler::ActionResult, 0, 0 );
      route->onEventItem( quest, *pPlayer, mob->getBNpcBaseId() );
      events.checkEvent( *pPlayer, id );
    };
    mob->setTriggerOwnerId( pPlayer->getId() + 1 );
    apply();
    if( mob->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
      return false;
    mob->setTriggerOwnerId( pPlayer->getId() );
    apply();
    if( mob->getInvincibilityType() != Common::InvincibilityNone || quest.getSeq() != sequence )
      return false;
    route->onBNpcKill( quest, *mob, *pPlayer );
    mob->hateListClear();
    area->removeActor( mob );
    return quest.getSeq() == 255;
  };
  if( !ambushItem( 66370, 137, 2, 2002052, 3, 4293258 ) )
    return failed( 66370, __LINE__ );
  if( !ambushItem( 66397, 180, 3, 2002089, 5, 4294228 ) )
    return failed( 66397, __LINE__ );

  // Start at a later site while the first one is still available. Using the
  // item early, on another player's enemy, or twice must not advance the hunt.
  struct Hunt
  {
    uint32_t id;
    uint16_t territory;
    std::array< std::pair< uint32_t, uint32_t >, 3 > sites;
  };
  const Hunt tribalHunts[] = {
    { 66764, 146, {{ { 2003168, 4553360 }, { 2003166, 4553358 }, { 2003167, 4553359 } }} },
    { 66774, 146, {{ { 2003193, 4572967 }, { 2003189, 4572963 }, { 2003192, 4572966 } }} },
    { 66786, 146, {{ { 2003215, 4572982 }, { 2003213, 4572980 }, { 2003214, 4572981 } }} },
    { 66806, 152, {{ { 2003382, 4573003 }, { 2003380, 4573001 }, { 2003381, 4573002 } }} }
  };
  for( const auto& hunt : tribalHunts )
  {
    auto area = territories.getTerritoryByTypeId( hunt.territory );
    auto route = scripts.getScript< ScriptAPI::QuestScript >( hunt.id );
    if( !area || !route )
      return failed( hunt.id, __LINE__ );
    pPlayer->setTerritoryTypeId( hunt.territory );
    pPlayer->setTerritoryId( area->getGuId() );
    quest = Quest( static_cast< uint16_t >( hunt.id ), 1, 0 );
    quest.setUI8EH( 3 );
    uint8_t count = 0;
    for( auto [ object, layout ] : hunt.sites )
    {
      events.eventStart( *pPlayer, object, hunt.id, Event::EventHandler::Talk, 0, 0 );
      route->onTalk( quest, *pPlayer, object );
      auto action = pPlayer->getCurrentAction();
      if( !action )
        return failed( hunt.id, __LINE__ );
      action->execute();
      pPlayer->setCurrentAction( nullptr );
      events.checkEvent( *pPlayer, hunt.id );
      auto mob = area->getActiveBNpcByLayoutIdAndTriggerOwner( layout, pPlayer->getId() );
      if( !mob || mob->getInvincibilityType() != Common::InvincibilityStayAlive )
        return failed( hunt.id, __LINE__ );
      auto apply = [ & ] {
        events.eventStart( *pPlayer, mob->getId(), hunt.id, Event::EventHandler::ActionResult, 0, 0 );
        route->onEventItem( quest, *pPlayer, mob->getBNpcBaseId() );
        events.checkEvent( *pPlayer, hunt.id );
      };
      apply();
      if( mob->getInvincibilityType() != Common::InvincibilityStayAlive )
        return failed( hunt.id, __LINE__ );
      mob->setHp( mob->getMaxHp() / 2 );
      mob->setTriggerOwnerId( pPlayer->getId() + 1 );
      apply();
      route->onBNpcKill( quest, *mob, *pPlayer );
      if( mob->getInvincibilityType() != Common::InvincibilityStayAlive || quest.getUI8AH() != count )
        return failed( hunt.id, __LINE__ );
      mob->setTriggerOwnerId( pPlayer->getId() );
      apply();
      apply();
      if( mob->getInvincibilityType() != Common::InvincibilityNone || quest.getUI8EH() != 3 - count )
        return failed( hunt.id, __LINE__ );
      route->onBNpcKill( quest, *mob, *pPlayer );
      route->onBNpcKill( quest, *mob, *pPlayer );
      mob->hateListClear();
      area->removeActor( mob );
      if( ++count < 3 && ( quest.getSeq() != 1 || quest.getUI8AH() != count || quest.getUI8EH() != 3 - count ) )
        return failed( hunt.id, __LINE__ );
    }
    if( quest.getSeq() != 255 )
      return failed( hunt.id, __LINE__ );
  }

  // Cid's magitek armor: scene 27 waits for the zero-argument Dismount yield
  // 232 before returning, and only a successful return after dismounting advances.
  {
    auto gai = scripts.getScript< ScriptAPI::QuestScript >( 66541 );
    if( !gai )
      return failed( 66541, __LINE__ );
    auto enterGai = [ & ] {
      events.eventStart( *pPlayer, pPlayer->getId(), 66541, Event::EventHandler::WithinRange, 0, 4322858 );
      gai->onWithinRange( quest, *pPlayer, 66541, 4322858, 0, 0, 0 );
      return pPlayer->getEvent( 66541 ) && pPlayer->getEvent( 66541 )->acceptsReturn( 27 );
    };

    // An unarmed return and an unrelated yield request must not dismount or advance.
    quest = Quest( static_cast< uint16_t >( 66541 ), 7, 0 );
    pPlayer->setMount( 14 );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 7 || pPlayer->getCurrentMount() != 14 )
      return failed( 66541, __LINE__ );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 233, 0, {} );
    if( pPlayer->getCurrentMount() != 14 )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 7 || pPlayer->getCurrentMount() != 14 )
      return failed( 66541, __LINE__ );

    // The yield must not dismount or credit at the wrong step or on another mount.
    quest = Quest( static_cast< uint16_t >( 66541 ), 7, 0 );
    pPlayer->setMount( 14 );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    quest.setSeq( 6 );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 232, 0, {} );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 6 || pPlayer->getCurrentMount() != 14 )
      return failed( 66541, __LINE__ );
    quest = Quest( static_cast< uint16_t >( 66541 ), 7, 0 );
    pPlayer->setMount( 5 );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 232, 0, {} );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 7 || pPlayer->getCurrentMount() != 5 )
      return failed( 66541, __LINE__ );

    // A valid yield dismounts 14 before the automatic resume and return advances.
    quest = Quest( static_cast< uint16_t >( 66541 ), 7, 0 );
    pPlayer->setMount( 14 );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 232, 0, {} );
    if( pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 8 || pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );

    // Cancelling after the dismount must not credit. Wedge remounts and re-entry works.
    quest = Quest( static_cast< uint16_t >( 66541 ), 7, 0 );
    pPlayer->setMount( 14 );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 232, 0, {} );
    if( pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 27, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
    if( quest.getSeq() != 7 || pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );
    if( !speak( 66541, 1006559, 30, 0 ) || pPlayer->getCurrentMount() != 14 )
      return failed( 66541, __LINE__ );
    if( !enterGai() )
      return failed( 66541, __LINE__ );
    events.handleYieldEventScene( *pPlayer, 66541, 27, 232, 0, {} );
    if( pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 27, 0, 0, {} );
    if( quest.getSeq() != 8 || pPlayer->getCurrentMount() )
      return failed( 66541, __LINE__ );

    // Wedge's next scene is 34, then /welcome advances the journal.
    if( !speak( 66541, 1006559, 34, 0 ) || quest.getSeq() != 9 )
      return failed( 66541, __LINE__ );
    events.eventStart( *pPlayer, 1006561, 66541, Event::EventHandler::Emote, 0, 41 );
    gai->onEmote( quest, 1006561, 41, *pPlayer );
    if( !pPlayer->getEvent( 66541 ) || !pPlayer->getEvent( 66541 )->acceptsReturn( 42 ) )
      return failed( 66541, __LINE__ );
    events.handleReturnEventScene( *pPlayer, 66541, 42, 0, 0, {} );
    if( quest.getSeq() != 10 )
      return failed( 66541, __LINE__ );
  }

  Logger::info( "{} regional quest offers, travel ranges, emotes, stealth, ambush items, action hits, hunt credit and delivery cancellation passed", tested );
  return true;
}
