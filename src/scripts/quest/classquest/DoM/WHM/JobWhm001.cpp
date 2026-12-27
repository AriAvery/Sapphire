#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Thyrus)
class JobWhm001 : public ScriptAPI::RelicReborn
{
public:
  JobWhm001() : RelicReborn( 66660 ) {}
};

EXPOSE_SCRIPT( JobWhm001 );
