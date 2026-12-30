#pragma once

#include <Common.h>

namespace Sapphire::World
{
  // QuestRoute stores server counters and completed sites in the six saved
  // bytes. The 3.3 journal can read entirely different fields for those same
  // sites and for virtual event items. Project a copy for both packet types.
  // Never feed these fields back into the route, ambush checks or persistence.
  inline Common::QuestData clientQuestData( Common::QuestData data )
  {
    constexpr auto stage = []( uint32_t handler, uint8_t sequence ) {
      return ( handler << 8 ) | sequence;
    };
    const auto key = stage( 0x10000u | data.c.questId, data.c.sequence );
    auto& v = data.b;
    const auto sites = data.c.UI8F;
    const auto done = [sites]( unsigned site ) { return ( sites >> ( 8 - site ) ) & 1; };
    const auto remaining = []( int total, int used ) { return used < total ? total - used : 0; };
    const auto count = v.UI8AL;
    // Snapshot the kill flags before writing client item counts to the same bytes.
    const auto defeats = [low = data.a.BitFlag16, high = data.a.BitFlag24]( int first, int last ) {
      uint8_t total = 0;
      for( int bit = first; bit <= last; ++bit )
        total += bit <= 8 ? ( low >> ( 8 - bit ) ) & 1 : ( high >> ( 24 - bit ) ) & 1;
      return total;
    };

    switch( key )
    {
      case stage( 65792, 6 ): // Kicking the Hornet's Nest
        // Legacy saves may have a stale emote flag or a lost ambush.
        // Only a credited kill hides a sack. BL counts goods, AL/BH the two enemies.
        data.c.UI8F = !v.UI8AH ? 0 : done( 1 ) || !done( 2 ) ? 0x80 : 0x40;
        v.UI8AL = data.c.UI8F == 0x80;
        v.UI8BH = data.c.UI8F == 0x40;
        v.UI8BL = v.UI8AH;
        break;

      case stage( 65856, 2 ): // Way Down in the Hole, including older saves still holding all four.
        v.UI8CL = remaining( 4, v.UI8AH );
        break;

      // The stage itself proves ownership of these event items. NPC trade
      // scenes read the quantities even for saves made by older routes.
      case stage( 65610, 255 ): // First Blood
      case stage( 65901, 2 ): // Best Laid Schemes
      case stage( 65906, 2 ): // Mask of Grief
      case stage( 65906, 3 ): // Mask of Grief
      case stage( 65962, 255 ): // Come, but Not Gone
      case stage( 65997, 1 ): // Sinking Doesmaga
      case stage( 65997, 2 ): // Sinking Doesmaga
      case stage( 65997, 3 ): // Sinking Doesmaga
      case stage( 65997, 4 ): // Sinking Doesmaga
      case stage( 66476, 2 ): // Blood for Blood
      case stage( 66476, 255 ): // Blood for Blood
      case stage( 66492, 255 ): // With the Utmost Care
      case stage( 66497, 255 ): // Representing the Representative
      case stage( 66510, 255 ): // Crazy Enough to Work
      case stage( 66598, 255 ): // Insulted Intelligence
      case stage( 66599, 255 ): // A Slave to the Aether
      case stage( 66600, 255 ): // The Pursuit of Power
      case stage( 66606, 255 ): // Double Dragoon
      case stage( 66636, 4 ): // In the Image of the Ancients
      case stage( 66636, 5 ): // In the Image of the Ancients
      case stage( 66636, 6 ): // In the Image of the Ancients
      case stage( 66714, 4 ): // All Things in Time
      case stage( 66715, 2 ): // The Resolute
      case stage( 66715, 4 ): // The Resolute
      case stage( 66715, 5 ): // The Resolute
      case stage( 66716, 255 ): // Laying the Foundation
      case stage( 66718, 255 ): // Rock-solid Protection
      case stage( 66729, 1 ): // Build on the Stone
      case stage( 66885, 3 ): // A Small-scale Operation
      case stage( 66887, 5 ): // If Wishes Were Horsebirds
      case stage( 66898, 255 ): // When Yugiri Met the Fraternity
      case stage( 66991, 5 ): // Picking Up the Sledge
      case stage( 67122, 1 ): // From on High
      case stage( 67130, 255 ): // Hope Springs Eternal
      case stage( 67150, 4 ): // A Gnathic Deity
      case stage( 67158, 255 ): // Mogwin's Trial
      case stage( 67255, 4 ): // Taint Misbehaving
      case stage( 67260, 255 ): // Trials of the Padjals
      case stage( 67529, 255 ): // The Spice of Life
      case stage( 67530, 1 ): // Noble Indiscretions
      case stage( 67531, 1 ): // A Child Apart
        v.UI8BH = 1;
        break;
      case stage( 66636, 3 ): // In the Image of the Ancients
      case stage( 67189, 255 ): // Tataru's Surprise
        v.UI8BH = 1;
        v.UI8BL = 1;
        break;
      case stage( 66894, 255 ): // Scouts in Distress
      case stage( 66909, 8 ): // Angry Angry Acolyte
      case stage( 67144, 255 ): // Purple Flame, Purple Flame
        v.UI8BH = 2;
        break;
      case stage( 66272, 255 ): // Buried Truth
        v.UI8BH = 2;
        v.UI8BL = 1;
        break;
      case stage( 66890, 255 ): // Full Belly, Happy Heart
        v.UI8BH = 2;
        v.UI8BL = 3;
        break;
      case stage( 65780, 1 ): // The Hazy Professor
      case stage( 65888, 3 ): // The Hidden Chapter
      case stage( 66004, 2 ): // Plowshares to Swords
      case stage( 66014, 4 ): // Kobolds and Indigents
      case stage( 66287, 2 ): // Hair Club for Hyur
      case stage( 66843, 255 ): // A Real Peach
      case stage( 67121, 255 ): // The First and Foremost
      case stage( 67141, 255 ): // From One Heretic to Another
      case stage( 67148, 255 ): // Gifts for the Outcasts
      case stage( 67156, 255 ): // Moghan's Trial
        v.UI8BH = 3;
        break;
      case stage( 66884, 8 ): // Promises to Keep
        v.UI8BH = 3;
        v.UI8BL = 1;
        break;
      case stage( 65766, 2 ): // Search and Seizure
      case stage( 65903, 255 ): // Aether on Demand
      case stage( 65947, 2 ): // Constant Carvings
      case stage( 66723, 255 ): // The Things We Do for Tea
      case stage( 66885, 255 ): // A Small-scale Operation
        v.UI8BH = 4;
        break;
      case stage( 66090, 2 ): // Harder than Rock
      case stage( 66094, 2 ): // The Spirit Is Willing
      case stage( 66295, 3 ): // Prickly Patients
      case stage( 66831, 3 ): // Heavenly Power
        v.UI8BH = 5;
        break;
      case stage( 66098, 3 ): // Keeping the Spirit Alive
        v.UI8BH = 6;
        break;
      case stage( 65997, 5 ): // Sinking Doesmaga
      case stage( 67025, 3 ): // The Boy from Gridania
        v.UI8BL = 1;
        break;
      case stage( 67034, 2 ): // Reach for the Starboard
      case stage( 67035, 2 ): // Larboard and Lodging
        v.UI8BL = 15;
        v.UI8CH = 5;
        v.UI8BH = 1;
        break;
      case stage( 65885, 255 ): // The Threat of Paucity
        v.UI8BL = 2;
        break;
      case stage( 65888, 4 ): // The Hidden Chapter
        v.UI8BL = 3;
        break;
      case stage( 66708, 4 ): // Show Me the Candy
      case stage( 66722, 255 ): // You're Gonna Carry That
        v.UI8BL = 4;
        break;
      case stage( 66704, 5 ): // Show Me the Candy
        v.UI8CH = 4;
        break;

      // Each delivery consumes one item only after a successful interaction.
      case stage( 66996, 2 ): // Brave New Companions
        v.UI8BH = remaining( 8, count );
        break;
      case stage( 67758, 1 ): // Sugar, Spice, and Everything Rice
        v.UI8EL = remaining( 2, v.UI8AH );
        v.UI8EH = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8BH = done( 3 );
        v.UI8BL = done( 4 );
        v.UI8CH = done( 5 );
        v.UI8CL = done( 6 );
        v.UI8DH = done( 7 );
        v.UI8DL = done( 8 );
        break;
      case stage( 66883, 6 ): // The Mother of Exiles
        v.UI8BH = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8BL = !done( 1 );
        v.UI8CH = !done( 2 );
        break;
      case stage( 67189, 1 ): // Tataru's Surprise
        v.UI8BH = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8BL = done( 1 );
        v.UI8CH = done( 2 );
        break;

      // Usable items must remain available until the objective (including
      // any ambush) actually completes. Canceled attempts change no totals.
      case stage( 66610, 2 ): // You'll Never Go Back
      case stage( 66611, 4 ): // International Relations
      case stage( 66611, 8 ):
      case stage( 66613, 4 ): // The Blood Must Flow
      case stage( 66887, 2 ): // If Wishes Were Horsebirds
      case stage( 66894, 1 ): // Scouts in Distress
      case stage( 66985, 5 ): // A Sylphlands Sting
      case stage( 66987, 3 ): // True to Form
        v.UI8BH = 1;
        break;
      case stage( 66613, 1 ): // The Blood Must Flow has three distinct bottles.
        v.UI8CH = !done( 1 );
        v.UI8CL = !done( 2 );
        v.UI8DH = !done( 3 );
        v.UI8AL = done( 1 );
        v.UI8BH = done( 2 );
        v.UI8BL = done( 3 );
        break;
      case stage( 66714, 1 ): // All Things in Time
        v.UI8BH = count;
        break;
      case stage( 66717, 3 ): // Better Late than Sever
        v.UI8BH = done( 1 ) + done( 2 );
        v.UI8BL = done( 3 ) + done( 4 ) + done( 5 );
        data.a.BitFlag16 = sites;
        break;
      case stage( 66722, 2 ): // You're Gonna Carry That
        v.UI8BH = v.UI8BL = count;
        break;
      case stage( 66723, 3 ): // The Things We Do for Tea
        v.UI8AH = v.UI8DH = count;
        v.UI8BH = done( 1 );
        v.UI8BL = done( 2 );
        break;
      case stage( 66726, 4 ): // You Have Selected Regicide
        // AL and site 1 mark the destination, not the first ambush.
        v.UI8AL = 0;
        data.a.BitFlag8 = 0;
        break;
      case stage( 66885, 4 ): // A Small-scale Operation
      case stage( 66890, 2 ): // Full Belly, Happy Heart
      case stage( 66894, 3 ): // Scouts in Distress
      case stage( 65903, 5 ): // Aether on Demand
        v.UI8BH = count;
        break;
      case stage( 66890, 3 ):
      case stage( 66890, 4 ):
        v.UI8BH = 2;
        v.UI8BL = count;
        break;
      case stage( 66895, 1 ): // The Gift of Eternity
        v.UI8AH = count;
        v.UI8BH = defeats( 1, 2 );
        v.UI8AL = defeats( 3, 4 );
        break;
      case stage( 66895, 2 ):
        v.UI8AH = count;
        v.UI8BH = defeats( 1, 4 );
        v.UI8AL = defeats( 5, 8 );
        break;
      case stage( 65589, 4 ): // Back and Fourth
        v.UI8AH = count;
        v.UI8BL = defeats( 1, 3 );
        v.UI8AL = defeats( 4, 6 );
        v.UI8BH = defeats( 17, 21 );
        break;
      case stage( 66719, 1 ): // Crate Go Kaboom
        v.UI8BH = count;
        v.UI8BL = remaining( 3, count );
        break;
      case stage( 66891, 1 ): // Writhing in the Dark
        v.UI8AH = count;
        v.UI8DH = defeats( 1, 2 );
        v.UI8AL = defeats( 3, 4 );
        v.UI8BH = defeats( 5, 6 );
        v.UI8BL = defeats( 7, 7 );
        v.UI8CH = defeats( 8, 8 );
        v.UI8CL = defeats( 17, 18 );
        v.UI8DL = remaining( 6, count );
        break;
      case stage( 66893, 2 ): // Fireworks and Fish Don't Mix
        v.UI8AH = count;
        v.UI8CH = defeats( 1, 2 );
        v.UI8BL = defeats( 3, 3 );
        v.UI8CL = defeats( 4, 5 );
        v.UI8BH = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8DH = remaining( 5, count );
        break;
      case stage( 66985, 1 ): // A Sylphlands Sting
        v.UI8BH = remaining( 3, count );
        break;
      case stage( 66986, 4 ): // Scattered Scions
      case stage( 66986, 7 ):
        v.UI8AH = count;
        v.UI8AL = done( 2 );
        v.UI8BH = done( 1 );
        v.UI8BL = remaining( 2, count );
        break;

      // Map each completed site to the counter tested by its own listener.
      // Some listeners also test a shared group count or a separate bit.
      case stage( 66711, 1 ): // The Price of Principles
      case stage( 66625, 1 ): // Pieces of the Past
      case stage( 66634, 1 ): // The Last Remnants
      case stage( 66637, 2 ): // For Your Fellow Man
      case stage( 66601, 2 ): // Good Vibrations
      case stage( 66638, 2 ): // The Beast Within
        v.UI8AH = count;
        v.UI8AL = done( 1 );
        v.UI8BH = done( 2 );
        v.UI8BL = done( 3 );
        v.UI8CH = done( 4 );
        v.UI8CL = done( 5 );
        break;
      case stage( 66614, 3 ): // Always Bet on Black
      case stage( 67686, 7 ): // Joining the Circus (CH holds the remaining items)
      case stage( 67129, 1 ): // Sense of Urgency
      case stage( 67154, 2 ): // Beyond the Clouds
      case stage( 67158, 1 ): // Mogwin's Trial
        v.UI8AH = count;
        v.UI8BL = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8BH = done( 3 );
        break;
      case stage( 67128, 2 ): // Meeting the Neighbors
        v.UI8AH = count;
        v.UI8AL = done( 3 );
        break;
      case stage( 67159, 1 ): // Moglin's Judgment
        v.UI8CL = done( 1 );
        v.UI8AL = done( 2 );
        v.UI8BH = done( 3 );
        v.UI8BL = done( 4 );
        v.UI8CH = done( 5 );
        break;
      case stage( 66832, 4 ): // Thank Heavensturn for You
        v.UI8BH = done( 1 );
        v.UI8AL = done( 2 ) + done( 3 );
        break;
      case stage( 66701, 2 ): // I Burn for You
        v.UI8AL = done( 1 ) + done( 2 );
        v.UI8BH = done( 3 ) + done( 4 ) + done( 5 );
        break;
      case stage( 65615, 5 ): // Chasing Ivy
      case stage( 65572, 2 ): // Sudul Eht Nioj
      case stage( 66910, 2 ): // They Came from the Deep
      case stage( 67018, 2 ): // Carline Memories
        v.UI8BH = done( 1 ) + done( 2 );
        v.UI8AL = done( 3 ) + done( 4 );
        if( data.c.questId == 67018 - 65536 )
          v.UI8BL = v.UI8AL + v.UI8BH;
        break;
      case stage( 67069, 2 ): // Stroking the Haft stores two individual counts.
        v.UI8AL = v.UI8BH;
        v.UI8BH = count;
        data.c.UI8F = ( v.UI8BH ? 0x80 : 0 ) | ( v.UI8AL ? 0x40 : 0 );
        break;
      case stage( 65766, 1 ): // Search and Seizure reserves client bit 1.
        data.c.UI8F = ( sites & 0xf0 ) >> 1;
        v.UI8CL = v.UI8AH;
        break;
      case stage( 66272, 1 ): // Buried Truth
        v.UI8CH = v.UI8AL;
        v.UI8BL = v.UI8BH;
        break;
    }
    return data;
  }
}
