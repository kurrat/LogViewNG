//---------------------------------------------------------------------------

#ifndef LogEntryUnitH
#define LogEntryUnitH
//---------------------------------------------------------------------------

class LogEntry
{
  public:
    int Thread;
    AnsiString Time;
    AnsiString Message;
    AnsiString ThreadName;
    LogEntry * Prev;
    LogEntry * Next;
    LogEntry * NextLine;
    int Line;
    int LineIdx;
    bool CRCOK;
};

//---------------------------------------------------------------------------
#endif
