//---------------------------------------------------------------------------

#ifndef LogEntryUnitH
#define LogEntryUnitH
#include "AsciiString.h"

//---------------------------------------------------------------------------

class LogEntry
{
  public:
    int Thread;
	CString Time;
    CString Message;
	CString ThreadName;
    LogEntry * Prev;
    LogEntry * Next;
    LogEntry * NextLine;
    int Line;
    int LineIdx;
    bool CRCOK;
};

//---------------------------------------------------------------------------
#endif
