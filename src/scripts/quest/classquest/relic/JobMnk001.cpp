#include "quest/classquest/relic/RelicReborn.h"

using namespace Sapphire;

// A Relic Reborn (Sphairai)
class JobMnk001 : public ScriptAPI::RelicReborn
{
public:
  JobMnk001() : RelicReborn( 66657 ) {}
};

EXPOSE_SCRIPT( JobMnk001 );
