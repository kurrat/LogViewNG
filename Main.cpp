//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop

#include "Main.h"
#include "Utilities.h"
#include <stdio.h>
#include "CheckSum.h"
#include "UserLogStyles.h"
#include "Syntax.h"
#include "SearchStatusForm.h"
#include "System.Win.Registry.hpp"
//---------------------------------------------------------------------------
#pragma package(smart_init)
#pragma link "drwatch"
#pragma link "mLED"
#pragma link "drwatch"
#pragma link "mLED"
#pragma link "drwatch"
#pragma link "mLED"
#pragma resource "*.dfm"
TMainForm *MainForm;

//---------------------------------------------------------------------------
__fastcall TMainForm::TMainForm(TComponent* Owner)
		: TForm(Owner)
{
  LoadedLogFile = "";
  _loading = true;
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::FormCreate(TObject *Sender)
{
	LogData = 0;

	Header  = "{\\rtf1\\ansi\\ansicpg1252\\uc1 \\deff0\\deflang1033\\deflangfe1033\n";
	Header += "{\\fonttbl\n";
	Header += "{\\f0\\froman\\fcharset0\\fprq2{\\*\\panose 02020603050405020304}Times New Roman;}\n";
	Header += "{\\f2\\fmodern\\fcharset0\\fprq1{\\*\\panose 02070309020205020404}Courier New;}\n";
	Header += "}\n";
	Header += "{\\colortbl;\n";
	Header += "\\red0\\green255\\blue255;\n";
	Header += "\\red0\\green0\\blue0;\n";
	Header += "\\red0\\green0\\blue255;\n";
	Header += "\\red128\\green128\\blue128;\n";
	Header += "\\red255\\green0\\blue255;\n";
	Header += "\\red128\\green128\\blue128;\n";
	Header += "\\red0\\green128\\blue0;\n";
	Header += "\\red0\\green255\\blue0;\n";
	Header += "\\red192\\green192\\blue192;\n";
	Header += "\\red128\\green0\\blue0;\n";
	Header += "\\red0\\green0\\blue128;\n";
	Header += "\\red128\\green128\\blue0;\n";
	Header += "\\red128\\green0\\blue128;\n";
	Header += "\\red255\\green0\\blue0;\n";
	Header += "\\red192\\green192\\blue192;\n";
	Header += "\\red0\\green128\\blue128;\n";
	Header += "\\red255\\green255\\blue255;\n";
	Header += "\\red255\\green255\\blue0;}\n";
	Header += "{\\stylesheet\n";
	Header += "{\\ql \\li0\\ri0\\widctlpar\\aspalpha\\aspnum\\faauto\\adjustright\\rin0\\lin0\\itap0 \\fs24\\lang2057\\langfe1033\\cgrid\\langnp2057\\langfenp1033 \\snext0 Normal;}\n";
	Header += "{\\*\\cs10 \\additive Default Paragraph Font;}\n";
	Header += "}\n";
	Header += "{\\info{\\title Text Gr\\'f6ssen}\n";
	Header += "{\\author Roger Kurrat}\n";
	Header += "{\\operator Roger Kurrat}\n";
	Header += "{\\creatim\\yr2002\\mo10\\dy10\\hr9\\min43}\n";
	Header += "{\\revtim\\yr2002\\mo10\\dy10\\hr10\\min12}\n";
	Header += "{\\version4}\n";
	Header += "{\\edmins29}\n";
	Header += "{\\nofpages1}\n";
	Header += "{\\nofwords0}\n";
	Header += "{\\nofchars0}\n";
	Header += "{\\nofcharsws0}\n";
	Header += "{\\vern8247}\n";
	Header += "}\n";
	Header += "\\paperw11906\\paperh16838\\margl1417\\margr1417\\margt1417\\margb1134\n";
	Header += "\\pard\\plain \\ql \\li0\\ri0\\widctlpar\\aspalpha\\aspnum\\faauto\\adjustright\\rin0\\lin0\\itap0\n";
	Header += "\\fs24\\lang2057\\langfe1033\\cgrid\\langnp2057\\langfenp1033\n";
	Header += "\n";
	Footer  = "}}\n";

	StyleFile = ParamStr(0);
	StyleFile = StyleFile.SubString( 1, StyleFile.Length() - 3 ) + ".style.txt";

	CreateLogStyles();

	Threads = new DataStore( "Threads", dsCollection );
	Threads->Sort();

	ThreadNames = new DataStore( "ThreadNames", dsCollection );
	ThreadNames->Sort();

	IgnoreStyles = new TStringList();

	FindLine = 0;

	pnlSearch->Width = 0;
	SetSearchPath( ParamStr(0) );

	_orgwinproc = WindowProc;
	WindowProc = SubClassWndProc;
}
//---------------------------------------------------------------------------

void TMainForm::SetSearchPath( CString FN )
{
	while( FN.SubString( FN.Length() , 1 ) != "\\" )
		FN.Delete( FN.Length(), 1 );

	FN.Delete( FN.Length(), 1 );
	txtSearchPath->Text = FN;
}

//---------------------------------------------------------------------------
void __fastcall TMainForm::FormDestroy(TObject *Sender)
{
	WindowProc = _orgwinproc;
	delete LogStyles;
	delete Threads;
	delete ThreadNames;
	delete IgnoreStyles;
	if( LogData )
		ClearList();
}
//---------------------------------------------------------------------------
void __fastcall TMainForm::SubClassWndProc(Messages::TMessage &Message)
{
	try
	{
		switch ( Message.Msg )
		{
			case WM_MOUSEWHEEL :
				try
				{
					int dist = ((short int)Message.WParamHi) / 120;
					ScrollV->Position = ScrollV->Position - 3 * dist;
				}
				catch ( Exception &E)
				{
					ShowMessage(E.Message);
				}
				break;

			default :
				_orgwinproc(Message);
		}
	}
	catch ( Exception &E )
	{
		ShowMessage(E.Message);
	}
}
//---------------------------------------------------------------------------
void TMainForm::CreateLogStyles()
{
	// standard log styles
	LogStyles = new DataStore( "LOGSTYLES", dsCollection );
	LogStyles->Sort();

	LogStyles->Use("ERROR",dsString)->SetString( "color=red;background=ltgray;style=bold" );
	LogStyles->Use("WARNING",dsString)->SetString( "color=black;background=yellow");
	LogStyles->Use("EXCEPTION",dsString)->SetString ( "color=black;background=red;style=bold");
	LogStyles->Use("EXCEPTIONLINE",dsString)->SetString ( "color=black;background=red;/style");
	LogStyles->Use("NOTE",dsString)->SetString ( "color=gray;style=italic");
	LogStyles->Use("NOTEB",dsString)->SetString ( "color=gray;style=italic;style=bold");
	LogStyles->Use("CLEAR",dsString)->SetString ( "/color;/background;/style");
	LogStyles->Use("MARK",dsString)->SetString ( "style=bold");
	LogStyles->Use("DEBUG",dsString)->SetString ( "color=maroon;style=italic;/background");
	LogStyles->Use("WEB",dsString)->SetString ( "color=navy;Style=ITALIC;Background=white");

	LogStyles->Use("OK",dsString)->SetString ( "color=green;style=bold");
	LogStyles->Use("NOK",dsString)->SetString ( "color=red;style=bold");

	LogStyles->Use("RSP",dsString)->SetString ( "color=gray");
	LogStyles->Use("RSPOK",dsString)->SetString ( "color=green");
	LogStyles->Use("RSPNOK",dsString)->SetString ( "color=red");

	LogStyles->Use("PIPE",dsString)->SetString ( "color=gray;style=italic");
	LogStyles->Use("PIPEOK",dsString)->SetString ( "color=green;style=bold");
	LogStyles->Use("PIPENOK",dsString)->SetString ( "color=red;style=bold");
	LogStyles->Use("PIPEANS",dsString)->SetString ( "color=gray;style=bold");

	LogStyles->Use("HIDDEN",dsString)->SetString ( "color=skyblue");
	LogStyles->Use("EVENT",dsString)->SetString ( "color=navy");

	LogStyles->Use("STATUS",dsString)->SetString ( "color=olive");
	LogStyles->Use("STATUSOK",dsString)->SetString ( "color=green;style=italic");
	LogStyles->Use("STATUSNOK",dsString)->SetString ( "color=red;style=italic");
	LogStyles->Use("RUNNING",dsString)->SetString ( "background=green;color=white;style=bold");
	LogStyles->Use("INITIALIZING",dsString)->SetString ( "background=aqua;color=black;style=bold");
	LogStyles->Use("WARNING",dsString)->SetString ( "background=yellow;color=black;style=bold");
	LogStyles->Use("ERROR",dsString)->SetString ( "background=red;color=white;style=bold");
	LogStyles->Use("IDLE",dsString)->SetString ( "background=white;color=black;style=bold");

	LogStyles->Use("DEVICESTATUS",dsString)->SetString ( "background=blue;color=white;style=bold");
	LogStyles->Use("DEVICEINFO",dsString)->SetString ( "background=silver;color=black;/style");
	LogStyles->Use("DEVICEMARK",dsString)->SetString ( "background=silver;color=red;style=bold");
	LogStyles->Use("LOGSTYLEDEF",dsString)->SetString ( "background=skyblue;color=black;/style");

	LogStyles->Use("TRACE",dsString)->SetString ( "color=teal");
	LogStyles->Use("MESSAGE",dsString)->SetString ( "color=yellow;background=black");
	LogStyles->Use("SQL",dsString)->SetString ( "color=green");
	LogStyles->Use("SYNC",dsString)->SetString ( "color=teal");

	LogStyles->Use("GEMINI",dsString)->SetString ( "color=black");
	LogStyles->Use("GEMINILINE",dsString)->SetString ( "color=black;style=bold");
	LogStyles->Use("GEMINIFWCMD",dsString)->SetString ( "color=black;style=italic");
	LogStyles->Use("GEMINIOK",dsString)->SetString ( "color=green;style=bold");
	LogStyles->Use("GEMININOK",dsString)->SetString ( "color=red;style=bold");
	LogStyles->Use("GEMINIERROR",dsString)->SetString ( "color=black;background=red;style=bold");

	if( FileExists( StyleFile ) )
	{
		TStringList * L = new TStringList();
		L->LoadFromFile( StyleFile );
		for( int i=0; i<L->Count; i++ )
		{
			CString line = L->Strings[i];
			int p = line.Pos( "<" );
			if( p )
			{
				CString name  = line.SubString( 1, p- 1 );
				CString value = line.SubString( p + 1, line.Length() - p - 1 );
				LogStyles->Use( name.UpperCase(), dsString)->SetString( value );
			}
		}
		delete L;
	}
	// create ignore style list
	PrepareIgnoreList();
}

//---------------------------------------------------------------------------

void TMainForm::ClearList()
{
	LogEntry * LI = LogData;
	LogEntry * Next;
	while( LI )
	{
		Next = LI->Next;
		delete LI;
		LI = Next;
	}
	LogData = 0;
}
//---------------------------------------------------------------------------

LogEntry * TMainForm::AddEntry(
	LogEntry * Base,
	int Line,
	int Thread,
	CString Time,
	CString& Message,
	bool CRCOK,
	CString ThreadName )
{
	LogEntry * LE = new LogEntry();
	LE->Thread = Thread;
	LE->Time = Time;
	LE->Message = Message;
	LE->Next = 0;
	LE->Line = Line;
	LE->CRCOK = CRCOK;
	LE->ThreadName = ThreadName;
	if( Base )
	{
		Base->Next = LE;
		LE->Prev = Base;
	}
	else
	{
		LogData = LE;
		LE->Prev = 0;
	}
	return LE;
}

//---------------------------------------------------------------------------
void __fastcall TMainForm::OpenClick(TObject *Sender)
{
	if( OpenDialog->Execute() )
	{
		FileList->Clear();
		LoadLogFile( OpenDialog->FileName );
	}
}
//---------------------------------------------------------------------------
long filesize(FILE *stream)
{
	long curpos, length;

	curpos = ftell(stream);
	fseek(stream, 0L, SEEK_END);
	length = ftell(stream);
	fseek(stream, curpos, SEEK_SET);
	return length;
}
//---------------------------------------------------------------------------

void TMainForm::LoadLogFile( CString FileName, unsigned int offset )
{
	const int bufSize = 32768;
	char* buf = 0;
	DWORD len;

	double t0 = Now();
	try
	{
		_loading = true;

		if( ( FileName != LoadedLogFile ) || ( offset > 0 ) )
		{
			FILE * TheFile = fopen( FileName.c_str(), "rt" );
			if( TheFile )
			{
				int Count = filesize( TheFile );
				if( Count == offset )
				{
					fclose( TheFile );
					_loading = false;
					ledActive->State = lsOFF;
					return;
				}

				if( offset > 0 )
				{
					fseek( TheFile, lastFilePosition, SEEK_SET );
					ledActive->State = lsON;
				}
				else
					ledActive->State = lsOFF;

				Progress->Max = Count;
				Progress->Position = 0;
				bool isTailing = false;

				buf = new char[bufSize];

				if( offset == 0 )
				{
					// bestehende Daten löschen
					ClearList();
					lineno = 0;
					readBytes = 0;
					LastTopLine = 0;
					maxlinelength = 0;
					LastTopLine = 0;

					Threads->SetType ( dsEmpty );
					Threads->SetType ( dsCollection );
					Threads->Sort();

					ThreadNames->SetType ( dsEmpty );
					ThreadNames->SetType ( dsCollection );
					ThreadNames->Sort();

					GeminiCheck = true;
					IsGemini = false;

					CRC = 0;
				}
				else
				{
					int Height     = PaintBox->Height;
					int LineHeight = PaintBox->Canvas->TextHeight( "Xy" );
					isTailing = ( ScrollV->Max - ScrollV->Position ) < ( Height / LineHeight );
				}

				// now parse the logfile
				LogEntry * Base = ( offset == 0 ) ? LogData : lastLogEntry;
				CString Line, t, h;
				int p;
				int Thread = 0;
				int LastThread = 0;
				CString Time = "";

				DataStore * T;
				CString ThreadName;

				char * ch;
				char * CRCData;

				CChecksum CheckSum;
				bool CRCOK;
				DWORD CRCCheck;

				int curline = 0;
				int lineLength = 0;

				if( IsGemini )
				{
					Thread = 0;
					t = "Pipetting";
					Time = "";
				}

				while ( !feof( TheFile ) )
				{
					memset( buf, 0, bufSize );
					if( fgets( buf, bufSize - 1, TheFile ) )
					{
						if( GeminiCheck )
							if( patpos( buf, " Gemini, Version [1-9].[0-9]" ) || patpos( buf, " EVOware, Version [1-9]" ) )
							{
								IsGemini = true;
								GeminiCheck = false;
							}
							if( ++curline > 10 )
								GeminiCheck = false;

						// find position of CRC or line end
						if( IsGemini )
						{
							Line = CString( buf );

							if( patmatch( Line.c_str(), "[A-Z] [0-9|2]:[0-9|2]:[0-9|2]", true ) )
							{
								t = buf[0];
								Thread = (int)(buf[0]);
								Time = Line.SubString(3,8);
								Line.Delete( 1, 10 );
							}
							else
							{
								if( Line.Pos( "          " ) )
									Line.Delete( 1, 10 );
							}

							CString pre = "<GEMINI>";
							if( patpos(buf,"Zeile[ |1-10][0-9|1-5] : ") )
								pre = "<GEMINILINE>";

							if( patpos(buf,"Line[ |1-10][0-9|1-5] : ") )
								pre = "<GEMINILINE>";

							if( patpos(buf," [->] [A-Z][1-9],") )
								pre = "<GEMINIFWCMD>";

							if( patpos(buf,"Named Pipe [0-9|1-3] Answer") )
							{
								if( patpos(buf,"Answer[ |1-5]\"0") )
									pre = "<GEMINIOK>";
								else
									pre = "<GEMININOK>";
							}
							if( patpos(buf,"           [*] [A-Z][1-9],") )
								pre = "<GEMINIERROR>";

							Line = pre + Line.SubString( 1, Line.Length() - 1 );
							CRCOK = true;
						}
						else
						{
							ch = buf;
							if( *ch )
							{
								// neu CRC von hinten suchen
								ch = StrEnd( ch );
								while( ( ch > buf ) && ( *ch != 2 ) )
									ch--;

								while( ( *ch != 2 ) && *ch )
									ch++;

								if( *ch == 2 )
								{
									*ch = 0;
									len = ch - buf;
									CRCData = ++ch;
									// find end of CRC
									while( ( *ch != 3 ) && *ch )
										ch++;

									if( *ch == 3 )
										*ch = 0;
								}
								else
								{
									CRCData = 0;
									ch--;
									len = ch - buf;
									*ch = 0;
								}

								if( CRCData )
								{
									CRC ^= len;
									CheckSum.BufferChecksum( (BYTE*)buf, len, CRC, false );

									// CRCData auswerten und vergleichen
									CRCCheck = 0;
									while( ch > CRCData )
									{
										ch--;
										CRCCheck = (CRCCheck << 4) | (*ch - 64);
									}

									CRCOK = CRCCheck == CRC;
								}
								else
									CRCOK = false;

								Line = CString( buf );
							}
						}

						p = IsGemini ? 0 : Line.Pos(" : ");

						if( ( p > 0 ) && ( p < 30 ) )
						{
							t = Line.SubString( 1, p - 1 );
							if( patmatch( t.c_str(), "[0-9|1-10]", false ) )
							{
								Thread = t.ToInt();
							}
							else
							{
								Thread = 0;
								ThreadName = t;
								if( !Threads->Get( ThreadName ) )
								{
									ThreadNames->Use( t, dsString )->SetString ( ThreadName );
									Threads->Use( ThreadName, dsBool )->SetBool ( true );
								}
							}
							Time = Line.SubString( p + 3, 19 );
							Line.Delete( 1, p + 24 );
						}

						lineno++;

						if( lineno < 3000 )
						{
							if( patmatch( Line.c_str(), "<logstyledef>", true ) )
							{
								Line.Delete( 1, 13 );
								int p = Line.Pos( "<" );
								int p2 = Line.Pos( ">" );
								CString tagName = Line.SubString( 1, p - 1 ).UpperCase();
								CString tagValue = Line.SubString( p + 1, p2 - p - 1 );
								LogStyles->Use( tagName, dsString )->SetString ( tagValue );
								// Line = "";
							}
						}

						lineLength = Line.Length();
						if( lineLength > 0 )
						{
							readBytes += lineLength + 12;
							int cll = lineLength;

							if( Thread != LastThread )
							{
								T = ThreadNames->Get( t );
								if( !T )
									ThreadName = "." + t;
								else
									ThreadName = T->GetString();

								int p;
								if( ( p = Line.Pos( "<threaddef>" ) ) > 0 )
								{
									ThreadName = Line.SubString( p + 11, 15 );
									if( ThreadName.Length() == 0 )
										ThreadName = "unknown";

									Line.Delete( p, 9000 );
									cll = Line.Length();
									T = 0;
								}

								if( ThreadName.SubString( 1, 1 ) != "." )
									LastThread = Thread;
								else
									LastThread = 0;

								if( !T )
								{
									ThreadNames->Use( t, dsString )->SetString ( ThreadName );
									Threads->Use( ThreadName, dsBool )->SetBool ( true );
								}
							}
							else
							{
								if( ( p = Line.Pos( "<threaddef>" ) ) > 0 )
								{
									ThreadName = Line.SubString( p + 11, 15 );
									if( ThreadName.Length() == 0 )
										ThreadName = "unknown";

									Line.Delete( p, 9000 );
									cll = Line.Length();
									ThreadNames->Use( t, dsString )->SetString ( ThreadName );
									Threads->Use( ThreadName, dsBool )->SetBool ( true );
								}
							}

							if( cll > 0 )
							{
								Base = AddEntry( Base, lineno, Thread, Time, Line, CRCOK, ThreadName );

								if( ( lineno & 4095 ) == 0 )
									Progress->Position = readBytes;

								if( cll > maxlinelength )
									maxlinelength = cll;
							}
						}
					}
				}

				lastFilePosition = ftell( TheFile );
				fclose( TheFile );

				lastLogEntry = Base;

				if( offset == 0 )
				{
					LoadedLogFile = FileName;
					statusPanel->Caption = "File " + FileName + " loaded in " + FormatDateTime( "nn:ss.zzz", Now() - t0 );

					Progress->Position = 0;
					ScrollV->Position = 0;

					ScrollH->Position = 0;
					ScrollH->Max = maxlinelength;

					PrepareThreadList();

					MainForm->Caption = "Pegasus Logfile Viewer - " + FileName;
					SetSearchPath( FileName );
				}
				else
				{
					int p = ScrollV->Position;
					int m = ScrollV->Max;
					FilterLogfile();
					if( isTailing )
						ScrollV->Position = p + ScrollV->Max - m;
				}

				ScrollV->Invalidate();
				_loading = false;
				PaintBoxPaint( 0 );
			}
			else
			{
				LoadedLogFile = "";
				MessageBeep(0);
			}
		}
		_loading = false;
	}
	catch( Exception &E )
	{
		statusPanel->Caption = "Error while loading log file: " + E.Message;
		CString lineBuf = CString( buf ).SubString( 1, len );
		ShowMessage( "Error while loading log file: " + E.Message + " with data: " + lineBuf + " length: " + len );
	}

	if( buf )
		delete [] buf;
}
//---------------------------------------------------------------------------
void TMainForm::PrepareThreadList()
{
	ThreadBox->Items->BeginUpdate();
	ThreadBox->Items->Clear();
	CStringList * SL = new CStringList();
	Threads->EnumerateChilds( SL, dsBool, false, "" );
	SL->Sort();
	for( int i=0; i<SL->Count(); i++ )
	{
		ThreadBox->Items->Add(SL->Get(i));
		ThreadBox->Checked[i] = true;
	}
	delete SL;
	ThreadBox->Items->EndUpdate();
	FilterLogfile();
}

//---------------------------------------------------------------------------

void TMainForm::PrepareIgnoreList()
{
	StyleBox->Items->BeginUpdate();
	StyleBox->Items->Clear();
	CStringList * SL = new CStringList();
	LogStyles->EnumerateChilds( SL, dsString, false, "" );
	SL->Sort();
	for( int i=0; i<SL->Count(); i++ )
	{
		StyleBox->Items->Add(SL->Get(i));
		StyleBox->Checked[i] = false;
	}
	delete SL;
	StyleBox->Items->EndUpdate();
	DoIgnoreStyle = false;
	FilterLogfile();
}

//---------------------------------------------------------------------------

void TMainForm::PrepareEdit(TStringList * SL)
{
	// create an RTF text out of the log file
	CString Text = Header;
	Text += "{\\f2\\fs20\n";
	LogEntry * LE = LogData;
	CString Line;
	int Count = 0;
	Progress->Position = 0;
	bool ShowLine = false;
	CString ThreadName;
	CString LastThreadName = "";
	try
	{
		while( LE )
		{
			ThreadName = LE->ThreadName;

			if( ThreadName != LastThreadName )
			{
				ShowLine = Threads->Get( ThreadName )->GetBool();
				LastThreadName = ThreadName;
			}

			if( ShowLine )
			{
				Line = "{\\i\\cf6 {\\b " + ThreadName + "} "
					+ LE->Time
					+ " | }"
					+ FormatMessage( LE->Message )
					+ "\\par \n";

				Text += Line;
			}

			LE = LE->Next;
			Count++;
			if( (Count & 15) == 0 )
				Progress->Position = Count;
		}
	}
	catch( Exception &E )
	{
		statusPanel->Caption = "Error processing lines: " + E.Message;
		ShowMessage( statusPanel->Caption );
	}

	Text += Footer;
	Progress->Position = 0;
	SL->Text = Text;
}

//---------------------------------------------------------------------------

CString __fastcall TMainForm::FormatMessage( CString &Msg )
{
	// apply RTF formatting to the message string
	CString Result = "";
	char * msg = new char[Msg.Length()+1];
	strcpy( msg, Msg.c_str() );
	char * line = msg;
	char * next;
	char * tag;
	char * sep;
	CString TempTag;
	char ends = 0;
	int ob = 0; // open brackets
	bool styles[4];
	bool colors[18];
	bool bgnds[18];

	for( int i=0; i<4; i++)
		styles[i] = false;

	for( int i=0; i<18; i++)
	{
		colors[i] = false;
		bgnds[i] = false;
	}
	//bool setfont = false;

	try
	{

		while (*line)
		{
			tag = gettag( line, next );
			// paint line
			if( *line )
			{
				CString S = CString(line);
				if( S.Pos("{") || S.Pos("}") || S.Pos("\\") )
				{
					CString S2 = "";
					char * c = S.c_str();
					while( *c )
					{
						if( (*c=='{') || (*c=='}') || (*c=='\\' ) )
							S2 += "\\";

						S2 += *c;
						c++;
					}
					S = S2;
				}
				Result += S;
			}

			// process tag
			if( tag )
			{
				sep = tag;
				while( *sep && ( *sep != '=' ) )
					sep++;

				if( ( *sep == 0 ) && ( *tag != '/' ) )
				{
					// this is a pre-defined token
					DataStore * DS = 0;

					if( strlen( tag ) > 0 )
						DS = LogStyles->Get( CString(tag) );

					if( DS )
						TempTag = UpperCase( DS->AsString() );

					if( DS )
						tag = TempTag.c_str();

					if( !DS )
					{
						TempTag = "<" + CString( tag ) + ">";
						Result += TempTag;
						tag = &ends;
					}
				}

				while( *tag )
				{
					sep = tag;
					while( *sep && ( *sep != ';' ) )
						sep++;

					if( Gleich( tag, "STYLE=", 6 ) )
					{
						tag += 6;
						if( QPos( tag, "BOLD" ) )
							{ Result += "{\\b "; styles[0] = true; ob++; }

						if( QPos( tag, "ITALIC" ) )
							{ Result += "{\\i "; styles[1] = true; ob++; }

						if( QPos( tag, "UNDERLINE" ) )
							{ Result += "{\\ul "; styles[2] = true; ob++; }

						if( QPos( tag, "STRIKEOUT" ) )
							{ Result += "{\\strike "; styles[3] = true; ob++; }
					}

					if( Gleich( tag, "/STYLE", 6 ) )
					{
						for( int i=0; i<4; i++ )
						{
							if( styles[i] )
							{
								Result += "}";
								ob--;
								styles[i] = false;
							}
						}
					}

					if( Gleich( tag, "COLOR=", 6 ) )
					{
						tag += 6;
						if( Gleich( tag, "AQUA", 4 ) )
							{ Result += "{\\cf1 "; colors[0] = true; ob++; }

						if( Gleich( tag, "BLACK", 5 ) )
							{ Result += "{\\cf2 "; colors[1] = true; ob++; }

						if( Gleich( tag, "BLUE", 4 ) )
							{ Result += "{\\cf3 "; colors[2] = true; ob++; }

						if( Gleich( tag, "DKGRAY", 6 ) )
							{ Result += "{\\cf4 "; colors[3] = true; ob++; }

						if( Gleich( tag, "FUCHSIA",7 ) )
							{ Result += "{\\cf5 "; colors[4] = true; ob++; }

						if( Gleich( tag, "GRAY", 4 ) )
							{ Result += "{\\cf6 "; colors[5] = true; ob++; }

						if( Gleich( tag, "GREEN", 5 ) )
							{ Result += "{\\cf7 "; colors[6] = true; ob++; }

						if( Gleich( tag, "LIME", 4 ) )
							{ Result += "{\\cf8 "; colors[7] = true; ob++; }

						if( Gleich( tag, "LTGRAY", 6 ) )
							{ Result += "{\\cf9 "; colors[8] = true; ob++; }

						if( Gleich( tag, "MAROON", 6 ) )
							{ Result += "{\\cf10 "; colors[9] = true; ob++; }

						if( Gleich( tag, "NAVY", 4 ) )
							{ Result += "{\\cf11 "; colors[10] = true; ob++; }

						if( Gleich( tag, "OLIVE", 5 ) )
							{ Result += "{\\cf12 "; colors[11] = true; ob++; }

						if( Gleich( tag, "PURPLE", 6 ) )
							{ Result += "{\\cf13 "; colors[12] = true; ob++; }

						if( Gleich( tag, "RED", 3 ) )
							{ Result += "{\\cf14 "; colors[13] = true; ob++; }

						if( Gleich( tag, "SILVER", 6 ) )
							{ Result += "{\\cf15 "; colors[14] = true; ob++; }

						if( Gleich( tag, "TEAL", 4 ) )
							{ Result += "{\\cf16 "; colors[15] = true; ob++; }

						if( Gleich( tag, "WHITE", 5 ) )
							{ Result += "{\\cf17 "; colors[16] = true; ob++; }

						if( Gleich( tag, "YELLOW", 6 ) )
							{ Result += "{\\cf18 "; colors[17] = true; ob++; }
					}

					if( Gleich( tag, "/COLOR", 6 ) )
					{
						for( int i=0; i<18; i++ )
						{
							if( colors[i] )
							{
								Result += "}";
								ob--;
								colors[i] = false;
							}
						}
					}

					if( Gleich( tag, "BACKGROUND=", 11 ) )
					{
						tag += 11;
						if( Gleich( tag, "AQUA", 4 ) )
							{ Result += "{\\highlight1 "; bgnds[0] = true; ob++; }

						if( Gleich( tag, "BLACK", 5 ) )
							{ Result += "{\\highlight2 "; bgnds[1] = true; ob++; }

						if( Gleich( tag, "BLUE", 4 ) )
							{ Result += "{\\highlight3 "; bgnds[2] = true; ob++; }

						if( Gleich( tag, "DKGRAY", 6 ) )
							{ Result += "{\\highlight4 "; bgnds[3] = true; ob++; }

						if( Gleich( tag, "FUCHSIA",7 ) )
							{ Result += "{\\highlight5 "; bgnds[4] = true; ob++; }

						if( Gleich( tag, "GRAY", 4 ) )
							{ Result += "{\\highlight6 "; bgnds[5] = true; ob++; }

						if( Gleich( tag, "GREEN", 5 ) )
							{ Result += "{\\highlight7 "; bgnds[6] = true; ob++; }

						if( Gleich( tag, "LIME", 4 ) )
							{ Result += "{\\highlight8 "; bgnds[7] = true; ob++; }

						if( Gleich( tag, "LTGRAY", 6 ) )
							{ Result += "{\\highlight9 "; bgnds[8] = true; ob++; }

						if( Gleich( tag, "MAROON", 6 ) )
							{ Result += "{\\highlight10 "; bgnds[9] = true; ob++; }

						if( Gleich( tag, "NAVY", 4 ) )
							{ Result += "{\\highlight11 "; bgnds[10] = true; ob++; }

						if( Gleich( tag, "OLIVE", 5 ) )
							{ Result += "{\\highlight12 "; bgnds[11] = true; ob++; }

						if( Gleich( tag, "PURPLE", 6 ) )
							{ Result += "{\\highlight13 "; bgnds[12] = true; ob++; }

						if( Gleich( tag, "RED", 3 ) )
							{ Result += "{\\highlight14 "; bgnds[13] = true; ob++; }

						if( Gleich( tag, "SILVER", 6 ) )
							{ Result += "{\\highlight15 "; bgnds[14] = true; ob++; }

						if( Gleich( tag, "TEAL", 4 ) )
							{ Result += "{\\highlight16 "; bgnds[15] = true; ob++; }

						if( Gleich( tag, "WHITE", 5 ) )
							{ Result += "{\\highlight17 "; bgnds[16] = true; ob++; }

						if( Gleich( tag, "YELLOW", 6 ) )
							{ Result += "{\\highlight18 "; bgnds[17] = true; ob++; }
					}

					if( Gleich( tag, "/BACKGROUND", 11 ) )
					{
						for( int i=0; i<18; i++ )
						{
							if( bgnds[i] )
							{
								Result += "}";
								ob--;
								bgnds[i] = false;
							}
						}
					}

					if( *sep==';' )
						sep++;

					tag = sep;
				}
			}

			if( !next )
				break;

			line = next;
		}

		// add any missing closing brackets
		while( ob > 0 )
		{
			Result += "}";
			ob--;
		}
	}
	catch( Exception &E )
	{
		statusPanel->Caption = "Error formatting line (" + Msg + ") : " + E.Message;
		ShowMessage( statusPanel->Caption );
	}

	delete [] msg;
	return Result;
}

//---------------------------------------------------------------------------


void __fastcall TMainForm::SaveClick(TObject *Sender)
{
	if( SaveDialog->Execute() )
	{
		TStringList * SL = new TStringList();
		PrepareEdit(SL);
		SL->SaveToFile( SaveDialog->FileName );
		delete SL;
	}
}
//---------------------------------------------------------------------------
void TMainForm::FilterLogfile()
{
	LogEntry * Line = LogData;
	LogEntry * LastLine = 0;
	LogEntry * NewTopLine = 0;
	int IDXcounter = 0;
	bool ShowLine = true;
	bool HideLine;
	CString LastThreadName = "";
	CString ThreadName;
	bool ignoreStyles = chkIgnore->Checked;

	while( Line )
	{
		ThreadName = Line->ThreadName;
		HideLine = false;

		if( ThreadName != LastThreadName )
		{
			ShowLine = Threads->Get( ThreadName )->GetBool();
			LastThreadName = ThreadName;
		}

		if( DoIgnoreStyle && ShowLine )
		{
			CString S;
			for( int i=0; i<IgnoreStyles->Count; i++ )
			{
				S = "<" + IgnoreStyles->Strings[i] + ">";
				bool found = Line->Message.UpperCase().Pos( S );
				HideLine = ( found && ignoreStyles ) || ( !found && !ignoreStyles );
			}
		}

		if( ShowLine && !HideLine )
		{
			IDXcounter++;
			Line->LineIdx = IDXcounter;
			Line->NextLine = 0;
			if( LastLine )
				LastLine->NextLine = Line;

			if( IDXcounter == 1 )
				FirstLine = Line;

			LastLine = Line;
			if( !NewTopLine && LastTopLine )
				if( LastTopLine->Line <= Line->Line )
					NewTopLine = Line;
		}

		Line = Line->Next;
	}
	ScrollV->Max = IDXcounter < 100 ? 100 : IDXcounter;

	if( NewTopLine )
	{
		ScrollV->Position = NewTopLine->LineIdx;
		LastTopLine = NewTopLine;
	}
	else
	{
		ScrollV->Position = 0;
		LastTopLine = 0;
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::PaintBoxPaint(TObject *Sender)
{
	if( _loading )
	{
		// shall we paint something here?
		return;
	}

	int TopLine    = ScrollV->Position;
	int LeftCol    = ScrollH->Position;
	int Height     = PaintBox->Height;
	int Width      = PaintBox->Width;
	int LineHeight = PaintBox->Canvas->TextHeight( "Xy" );

	LogEntry * Line = FirstLine;
		if( LastTopLine )
			if( LastTopLine->Line <= TopLine )
				Line = LastTopLine;

	// die erste Zeile finden
	while( Line )
	{
		if( Line->LineIdx < TopLine )
			Line = Line->NextLine;
		else
			break;
	}
	if( LastTopLine != Line )
		LastTopLine = Line;

	// die draw routine für jede Zeile aufrufen
	int TopPos = 0;
	TRect Rect;
	CString ThreadName;
	while( TopPos < Height )
	{
		Rect.Left  = 0;
		Rect.Right = Width;
		Rect.Top = TopPos;

		if( ( TopPos + LineHeight + 1) > Height )
			Rect.Bottom = Height;
		else
			Rect.Bottom = TopPos + LineHeight;

		PaintBox->Canvas->Brush->Color = TStyleManager::ActiveStyle->GetSystemColor( clWindow );
		PaintBox->Canvas->Font->Color = TStyleManager::ActiveStyle->GetSystemColor( clWindowText );

		if( Line )
		{
			ThreadName = Line->ThreadName;
			try
			{
				LogListDrawItem( PaintBox->Canvas, Line, ThreadName, LeftCol, Rect );
			}
			catch(...) {};
			Line = Line->NextLine;
		}
		else
		{
			PaintBox->Canvas->Brush->Color = clMedGray;
			PaintBox->Canvas->FillRect( Rect );
		}

		TopPos = Rect.Bottom;
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::LogListDrawItem(
	TCanvas *Control,
	LogEntry * Line,
	CString &ThreadName,
	int FirstChar,
	TRect &Rect)
{
	// color the lines
	TCanvas *pCanvas = Control;
	TColor OrgColor = pCanvas->Font->Color;
	TColor OrgBg = pCanvas->Brush->Color;
	int OrgRight = Rect.Right;

	// zuerst line nummer, thread und datetime ausgeben
	pCanvas->Font->Style = TFontStyles();
	Rect.Right = 50;

	if( !Line->CRCOK )
		pCanvas->Brush->Color = clRed;

	pCanvas->FillRect( Rect );
	int tw = pCanvas->TextWidth( CString(Line->Line) );
	pCanvas->TextOut( Rect.Right - tw - 3, Rect.Top, CString( Line->Line ) );
	Rect.Left  = Rect.Right;
	Rect.Right = Rect.Left + 90;

	if( !Line->CRCOK )
		pCanvas->Brush->Color = clRed;
//	else
//		pCanvas->Brush->Color = TStyleManager::ActiveStyle->GetSystemColor( clBtnShadow );

//	pCanvas->Font->Style = pCanvas->Font->Style<< fsBold;
	pCanvas->Font->Color = TStyleManager::ActiveStyle->GetSystemColor( clBtnText );

	pCanvas->FillRect( Rect );
	tw = pCanvas->TextWidth( ThreadName );
	pCanvas->TextOut( Rect.Right-tw-3, Rect.Top, ThreadName );
	Rect.Left  = Rect.Right;
	Rect.Right = Rect.Left + 130;

	if( !Line->CRCOK )
		pCanvas->Brush->Color = clRed;
	else
		pCanvas->Brush->Color = TStyleManager::ActiveStyle->GetSystemColor( clBtnFace );

	pCanvas->Font->Style = TFontStyles();
	pCanvas->FillRect( Rect );
	pCanvas->TextOut( Rect.Left + 5, Rect.Top, CString( Line->Time ) );
	Rect.Left  = Rect.Right;
	Rect.Right = OrgRight;

	pCanvas->Brush->Color = OrgBg;
	pCanvas->Font->Color = OrgColor;
	pCanvas->FillRect(Rect);

	char* linedata = new char[8192];
	CString l = Line->Message.SubString( 1, 8190 );
	strcpy( linedata, l.c_str() );

	char * line = linedata;
	int p = Rect.Left + 3;
	char * next;
	char * tag;
	char * sep;
	CString TempTag = "";
	char ends = 0;
	bool setfont = false;

	while (*line)
	{
		tag = gettag( line, next );
		// paint line
		if( *line )
		{
			while( *line && FirstChar )
			{
				line++;
				FirstChar--;
			}

			CString s = CString(line).asUTF8();
			int len = CString::Utf8Len( s.c_str() );
			wchar_t* str = new wchar_t[len+1];
			CString::Utf8ToWordStr((WORD*)str, s.c_str(), len);
			TextOutW(pCanvas->Handle, p, Rect.Top, str, len);
			SIZE textsize;
			GetTextExtentPoint32W(pCanvas->Handle,str,len,&textsize);
			delete [] str;
			p += textsize.cx;
		}
		// process tag
		if( tag )
		{
			sep = tag;
			while( *sep && ( *sep != '=' ) )
				sep++;

			if( ( *tag == '#' ) )
			{
				tag++;
				CString NUM = CString( tag );
				int num = 32;
				try
				{
					num = NUM.ToInt();
				}
				catch( ... ) {};

				char ch = num;
				pCanvas->TextOut( p, Rect.Top, ch );
				p += pCanvas->TextWidth( ch );
				*tag = 0;
			}

		if( ( *sep == 0 ) && ( *tag != 0 ) &&
			!patmatch( tag, "/STYLE*" ) &&
			!patmatch( tag, "/COLOR*" ) &&
			!patmatch( tag, "/BACKGROUND*" ) )
			{
				// this is a pre-defined token
				DataStore * DS = 0;
				try
				{
					if( *tag )
						DS = LogStyles->Get( CString(tag) );
				}
				catch(...)
				{
					DS = 0;
				}

				if( DS )
					TempTag = UpperCase(DS->AsString());

				if( DS )
					tag = TempTag.c_str();
				else
				{
					TempTag = "<" + CString(tag) + ">";
					while( TempTag.Length() && FirstChar )
					{
						TempTag.Delete(1,1);
						FirstChar--;
					}
					pCanvas->TextOut(p, Rect.Top, TempTag);
					p += pCanvas->TextWidth(TempTag);
					tag = &ends;
				}
			}

			while( *tag )
			{
				sep = tag;
				while( *sep && (*sep!=';') )
					sep++;

				if( (*sep == 0) && patmatch( tag, "CHR=*" ) )
				{
					TFontStyles currentStyle = pCanvas->Font->Style;
					TColor currentFontColor = pCanvas->Font->Color;
					TColor currentBrushColor = pCanvas->Brush->Color;

					pCanvas->Font->Style = currentStyle;
					pCanvas->Font->Color = clWhite;
					pCanvas->Brush->Color = clGray;

					tag += 4;
					UnicodeString c = " " + getAsciiCode( CString( tag ).ToInt() ) + " ";
					pCanvas->TextOut( p, Rect.Top, c );
					p += pCanvas->TextWidth( c );

					pCanvas->Font->Style = currentStyle;
					pCanvas->Font->Color = currentFontColor;
					pCanvas->Brush->Color = currentBrushColor;
				}

				if( Gleich( tag, "STYLE=", 6 ) )
				{
					tag += 6;
					pCanvas->Font->Style = TFontStyles();
					if( QPos( tag, "BOLD" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsBold;

					if( QPos( tag, "ITALIC" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsItalic;

					if( QPos( tag, "UNDERLINE" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsUnderline;

					if( QPos( tag, "STRIKEOUT" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsStrikeOut;
				}
				if( Gleich( tag, "/STYLE", 6 ) )
					pCanvas->Font->Style = TFontStyles();

				if( Gleich( tag, "FONT=", 5 ) )
				{
					tag += 5;
					CString Name = CString(tag);
					if( Name.Pos(">") )
						Name = Name.SubString( 1, Name.Pos(">") - 1 );

					if( Name.Pos(",") )
						Name = Name.SubString( 1, Name.Pos(",") - 1 );

					pCanvas->Font->Name = Name;
					setfont = true;
				}

				if( Gleich( tag, "/FONT", 5 ) )
				{
					pCanvas->Font->Name = "Arial";
					setfont = false;
				}

				if( Gleich( tag, "COLOR=", 6 ) )
				{
				  tag += 6;
				  if( Gleich( tag, "AQUA", 4 ) ) pCanvas->Font->Color = clAqua;
				  if( Gleich( tag, "BLACK", 5 ) ) pCanvas->Font->Color = clBlack;
				  if( Gleich( tag, "BLUE", 4 ) ) pCanvas->Font->Color = clBlue;
				  if( Gleich( tag, "CREAM", 0 ) ) pCanvas->Font->Color = clCream;
				  if( Gleich( tag, "DKGRAY", 6 ) ) pCanvas->Font->Color = clDkGray;
				  if( Gleich( tag, "FUCHSIA",7 ) ) pCanvas->Font->Color = clFuchsia;
				  if( Gleich( tag, "GRAY", 4 ) ) pCanvas->Font->Color = clGray;
				  if( Gleich( tag, "GREEN", 5 ) ) pCanvas->Font->Color = clGreen;
				  if( Gleich( tag, "LIME", 4 ) ) pCanvas->Font->Color = clLime;
				  if( Gleich( tag, "LTGRAY", 6 ) ) pCanvas->Font->Color = clLtGray;
				  if( Gleich( tag, "MAROON", 6 ) ) pCanvas->Font->Color = clMaroon;
				  if( Gleich( tag, "MEDGRAY", 7 ) ) pCanvas->Font->Color = clMedGray;
				  if( Gleich( tag, "MONEYGREEN", 10 ) ) pCanvas->Font->Color = clMoneyGreen;
				  if( Gleich( tag, "NAVY", 4 ) ) pCanvas->Font->Color = clNavy;
				  if( Gleich( tag, "OLIVE", 5 ) ) pCanvas->Font->Color = clOlive;
				  if( Gleich( tag, "PURPLE", 6 ) ) pCanvas->Font->Color = clPurple;
				  if( Gleich( tag, "RED", 3 ) ) pCanvas->Font->Color = clRed;
				  if( Gleich( tag, "SILVER", 6 ) ) pCanvas->Font->Color = clSilver;
				  if( Gleich( tag, "SKYBLUE", 7 ) ) pCanvas->Font->Color = clSkyBlue;
				  if( Gleich( tag, "TEAL", 4 ) ) pCanvas->Font->Color = clTeal;
				  if( Gleich( tag, "WHITE", 5 ) ) pCanvas->Font->Color = clWhite;
				  if( Gleich( tag, "YELLOW", 6 ) ) pCanvas->Font->Color = clYellow;
				}
				if( Gleich( tag, "/COLOR", 6 ) )
				{
				  pCanvas->Font->Color = OrgColor;
				}
				if( Gleich( tag, "BACKGROUND=", 11 ) )
				{
				  tag += 11;
				  if( Gleich( tag, "AQUA", 4 ) ) pCanvas->Brush->Color = clAqua;
				  if( Gleich( tag, "BLACK", 5 ) ) pCanvas->Brush->Color = clBlack;
				  if( Gleich( tag, "BLUE", 4 ) ) pCanvas->Brush->Color = clBlue;
				  if( Gleich( tag, "CREAM", 0 ) ) pCanvas->Brush->Color = clCream;
				  if( Gleich( tag, "DKGRAY", 6 ) ) pCanvas->Brush->Color = clDkGray;
				  if( Gleich( tag, "FUCHSIA",7 ) ) pCanvas->Brush->Color = clFuchsia;
				  if( Gleich( tag, "GRAY", 4 ) ) pCanvas->Brush->Color = clGray;
				  if( Gleich( tag, "GREEN", 5 ) ) pCanvas->Brush->Color = clGreen;
				  if( Gleich( tag, "LIME", 4 ) ) pCanvas->Brush->Color = clLime;
				  if( Gleich( tag, "LTGRAY", 6 ) ) pCanvas->Brush->Color = clLtGray;
				  if( Gleich( tag, "MAROON", 6 ) ) pCanvas->Brush->Color = clMaroon;
				  if( Gleich( tag, "MEDGRAY", 7 ) ) pCanvas->Brush->Color = clMedGray;
				  if( Gleich( tag, "MONEYGREEN", 10 ) ) pCanvas->Brush->Color = clMoneyGreen;
				  if( Gleich( tag, "NAVY", 4 ) ) pCanvas->Brush->Color = clNavy;
				  if( Gleich( tag, "OLIVE", 5 ) ) pCanvas->Brush->Color = clOlive;
				  if( Gleich( tag, "PURPLE", 6 ) ) pCanvas->Brush->Color = clPurple;
				  if( Gleich( tag, "RED", 3 ) ) pCanvas->Brush->Color = clRed;
				  if( Gleich( tag, "SILVER", 6 ) ) pCanvas->Brush->Color = clSilver;
				  if( Gleich( tag, "SKYBLUE", 7 ) ) pCanvas->Brush->Color = clSkyBlue;
				  if( Gleich( tag, "TEAL", 4 ) ) pCanvas->Brush->Color = clTeal;
				  if( Gleich( tag, "WHITE", 5 ) ) pCanvas->Brush->Color = clWhite;
				  if( Gleich( tag, "YELLOW", 6 ) ) pCanvas->Brush->Color = clYellow;
				}

				if( Gleich( tag, "/BACKGROUND", 11 ) )
				{
					pCanvas->Brush->Color = OrgBg;
				}

				if( *sep==';' ) sep++;
					tag = sep;
			}
		}
		if( !next )
			break;

		line = next;
	}

	delete [] linedata;

	Rect.Left = p;
	pCanvas->FillRect(Rect);

	pCanvas->Font->Color = OrgColor;
	pCanvas->Brush->Color = OrgBg;

	if( setfont )
		pCanvas->Font->Name = "Arial";
}
//---------------------------------------------------------------------------

CString TMainForm::getAsciiCode( UINT code )
{
	if( Number1->Checked )
		return CString( code );

	switch( code )
	{
		case 0:
			return "NUL"; // Null character

		case 1:
			return "SOH";	// Start of heading

		case 2:
			return "STX";	// Start of text

		case 3:
			return "ETX";	// End of text

		case 4:
			return "EOT";	// End of transmission

		case 5:
			return "ENQ";	// Enquiry, goes with ACK; old HP flow control

		case 6:
			return "ACK";	// Acknowledge, clears ENQ logon hand

		case 7:
			return "BEL";	// Bell, rings the bell...

		case 8:
			return "BS";	// Backspace

		case 9:
			return "HT";	// Horizontal tab

		case 10:
			return "LF";	// Line Feed

		case 11:
			return "VT";	// Vertical tab

		case 12:
			return "FF";	// Form Feed, page eject

		case 13:
			return "CR";	// Carriage Return

		case 14:
			return "SO";	// Shift Out

		case 15:
			return "SI";	// Shift In

		case 16:
			return "DLE";	// Data link escape

		case 17:
			return "DC1";	// Device control 1

		case 18:
			return "DC2";	// Device control 2

		case 19:
			return "DC3";	// Device control 3

		case 20:
			return "DC4";	// Device control 4

		case 21:
			return "NAK";	// Negative acknowledge

		case 22:
			return "SYN";	// Synchronous idle

		case 23:
			return "ETB";	// End transmission block

		case 24:
			return "CAN";	// Cancel

		case 25:
			return "EM";	// End of medium, Control-Y interrupt

		case 26:
			return "SUB";	// Substitute

		case 27:
			return "ESC";	// Escape, next character is not echoed

		case 28:
			return "FS";	// File separator

		case 29:
			return "GS";	// Group separator

		case 30:
			return "RS";	// Record separator

		case 31:
			return "US";	// Unit separator
	}

	return CString( code );
}

//---------------------------------------------------------------------------

void __fastcall TMainForm::ScrollVChange(TObject *Sender)
{
	PaintBoxPaint( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::ThreadBoxClickCheck(TObject *Sender)
{
	for( int i=0; i<ThreadBox->Items->Count; i++ )
	{
		Threads->Get( CString( ThreadBox->Items->Strings[i] ) )->SetBool ( ThreadBox->Checked[i] );
	}

	FilterLogfile();
	PaintBoxPaint( Sender );
	ScrollV->SetFocus();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::SelectAll1Click(TObject *Sender)
{
	for( int i=0; i<ThreadBox->Items->Count; i++ )
	{
		ThreadBox->Checked[i] = true;
		Threads->Get( CString( ThreadBox->Items->Strings[i] ) )->SetBool ( ThreadBox->Checked[i] );
	}

	FilterLogfile();
	PaintBoxPaint( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::SelectNone1Click(TObject *Sender)
{
	for( int i=0; i<ThreadBox->Items->Count; i++ )
	{
		ThreadBox->Checked[i] = false;
		Threads->Get( CString( ThreadBox->Items->Strings[i] ) )->SetBool ( ThreadBox->Checked[i] );
	}

	FilterLogfile();
	PaintBoxPaint( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::RevertSelection1Click(TObject *Sender)
{
	for( int i=0; i<ThreadBox->Items->Count; i++ )
	{
		ThreadBox->Checked[i] = !ThreadBox->Checked[i];
		Threads->Get( CString( ThreadBox->Items->Strings[i] ) )->SetBool ( ThreadBox->Checked[i] );
	}

	FilterLogfile();
	PaintBoxPaint( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::ExitClick(TObject *Sender)
{
	Close();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::StartUpTimer(TObject *Sender)
{
	StartUp->Enabled = false;
	CString Param = ParamStr( 1 );
	if( Param != "" )
		LoadLogFile( Param );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::ScrollHChange(TObject *Sender)
{
	PaintBoxPaint( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnSearchClick(TObject *Sender)
{
	// search for text from begin
	CString Search = txtSearch->Text.UpperCase();
	FindLine = FirstLine;
	while( FindLine )
	{
		CString S = FindLine->Message.UpperCase();
		if( patpos( S.c_str(), Search.c_str() ) )
		{
			ScrollV->Position = FindLine->LineIdx;
			PaintBoxPaint( Sender );
			return;
		}
		FindLine = FindLine->NextLine;
	}
	MessageBeep(0);
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnSearchNextClick(TObject *Sender)
{
	// search next occurance
	CString Search = txtSearch->Text.UpperCase();
	if( FindLine )
		FindLine = FindLine->NextLine;

	while( FindLine )
	{
		CString S = FindLine->Message.UpperCase();
		if( patpos( S.c_str(), Search.c_str() ) )
		{
			ScrollV->Position = FindLine->LineIdx;
			PaintBoxPaint( Sender );
			return;
		}
		FindLine = FindLine->NextLine;
	}
	MessageBeep(0);
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::txtSearchKeyPress(TObject *Sender, char &Key)
{
	if( Key == 13 )
	{
		btnSearchClick(Sender);
		Key = 0;
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnUserLogStylesClick(TObject *Sender)
{
	if( FileExists( StyleFile ) )
		UsrLogForm->Memo1->Lines->LoadFromFile( StyleFile );

	if( UsrLogForm->ShowModal() == mrOk )
	{
		UsrLogForm->Memo1->Lines->SaveToFile( StyleFile );
		delete LogStyles;
		CreateLogStyles();
		PaintBoxPaint( Sender );
	}
	else
	{
		if( FileExists( StyleFile ) )
			UsrLogForm->Memo1->Lines->LoadFromFile( StyleFile );
		else
			UsrLogForm->Memo1->Lines->SaveToFile( StyleFile );
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::StyleBoxClickCheck(TObject *Sender)
{
	IgnoreStyles->Clear();
	DoIgnoreStyle = false;

	for( int i=0; i<StyleBox->Items->Count; i++ )
	{
		if( StyleBox->Checked[i] )
		{
			IgnoreStyles->Add( StyleBox->Items->Strings[i] );
			DoIgnoreStyle = true;
		}
	}
	FilterLogfile();
	PaintBoxPaint( Sender );
  	ScrollV->SetFocus();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnSerachBarClick(TObject *Sender)
{
	if( pnlSearch->Width == 0 )
		pnlSearch->Width = 400;
	else
		pnlSearch->Width = 0;
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnFindAllClick(TObject *Sender)
{
	// search for text from begin
	CString Search = txtSearch->Text.UpperCase();
	LogEntry * Line = FirstLine;
	FindList->Items->Clear();
	FindList->Items->BeginUpdate();
	while( Line )
	{
		CString S = Line->Message.UpperCase();
		if( patpos( S.c_str(), Search.c_str() ) )
		{
			CString S = CString( Line->Line ) + ": " + Line->Message;
			FindList->Items->Add( S );
		}
		Line = Line->NextLine;
	}
	FindList->Items->EndUpdate();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::FindListDrawItem(TWinControl *Control,
      int Index, TRect &Rect, TOwnerDrawState State)
{
	// color the lines
	TCanvas *pCanvas = ((TListBox *)Control)->Canvas;
	TColor OrgColor = pCanvas->Font->Color;
	TColor OrgBg = pCanvas->Brush->Color;

	//pCanvas->FillRect(Rect);

	CString Line = ((TListBox *)Control)->Items->Strings[Index];
	char * line = Line.c_str();
	int p = Rect.Left;
	char * next;
	char * tag;
	char * sep;
	CString TempTag;
	char ends = 0;
	int FirstChar = 0;
	bool setfont = false;

	while (*line)
	{
		tag = gettag( line, next );
		// paint line
		if( *line )
		{
			while( *line && FirstChar )
			{
				line++;
				FirstChar--;
			}
			pCanvas->TextOut( p, Rect.Top, line );
			p += pCanvas->TextWidth( line );
		}

		// process tag
		if( tag )
		{
			sep = tag;
			while( *sep && ( *sep != '=' ) )
				sep++;

			if( ( *tag == '#' ) )
			{
				tag++;
				CString NUM = CString( tag );
				int num = 32;
				try
				{
					num = NUM.ToInt();
				}
				catch( ... ) {};

				char ch = num;
				pCanvas->TextOut( p, Rect.Top, ch );
				p += pCanvas->TextWidth( ch );
			}

			if( ( *sep == 0 ) && ( *tag != '/' ) && ( *tag != '#' ) && ( *tag != 0 ) )
			{
				// this is a pre-defined token
				DataStore * DS = 0;
				if( *tag )
					DS = LogStyles->Get( CString( tag ) );

				if( DS )
					TempTag = UpperCase(DS->AsString());

				if( DS )
					tag = TempTag.c_str();
				else
				{
					TempTag = "<" + CString(tag) + ">";
					while( TempTag.Length() && FirstChar )
					{
						TempTag.Delete(1,1);
						FirstChar--;
					}
					pCanvas->TextOut(p, Rect.Top, TempTag);
					p += pCanvas->TextWidth(TempTag);
					tag = &ends;
				}
			}
			while( *tag )
			{
				sep = tag;
				while( *sep && (*sep!=';') )
					sep++;

				if( Gleich( tag, "STYLE=", 6 ) )
				{
					tag += 6;
					pCanvas->Font->Style = TFontStyles();
					if( QPos( tag, "BOLD" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsBold;

					if( QPos( tag, "ITALIC" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsItalic;

					if( QPos( tag, "UNDERLINE" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsUnderline;

					if( QPos( tag, "STRIKEOUT" ) )
						pCanvas->Font->Style = pCanvas->Font->Style<< fsStrikeOut;
				}

				if( Gleich( tag, "/STYLE", 6 ) )
					pCanvas->Font->Style = TFontStyles();

				if( Gleich( tag, "FONT=", 5 ) )
				{
					tag += 5;
					CString Name = CString(tag);
					if( Name.Pos(">") )
						Name = Name.SubString( 1, Name.Pos(">") - 1 );

					if( Name.Pos(",") )
						Name = Name.SubString( 1, Name.Pos(",") - 1 );

					pCanvas->Font->Name = Name;
					setfont = true;
				}

				if( Gleich( tag, "/FONT", 5 ) )
				{
					pCanvas->Font->Name = "Arial";
					setfont = false;
				}

				if( Gleich( tag, "COLOR=", 6 ) )
				{
					tag += 6;
					if( Gleich( tag, "AQUA", 4 ) ) pCanvas->Font->Color = clAqua;
					if( Gleich( tag, "BLACK", 5 ) ) pCanvas->Font->Color = clBlack;
					if( Gleich( tag, "BLUE", 4 ) ) pCanvas->Font->Color = clBlue;
					if( Gleich( tag, "CREAM", 0 ) ) pCanvas->Font->Color = clCream;
					if( Gleich( tag, "DKGRAY", 6 ) ) pCanvas->Font->Color = clDkGray;
					if( Gleich( tag, "FUCHSIA",7 ) ) pCanvas->Font->Color = clFuchsia;
					if( Gleich( tag, "GRAY", 4 ) ) pCanvas->Font->Color = clGray;
					if( Gleich( tag, "GREEN", 5 ) ) pCanvas->Font->Color = clGreen;
					if( Gleich( tag, "LIME", 4 ) ) pCanvas->Font->Color = clLime;
					if( Gleich( tag, "LTGRAY", 6 ) ) pCanvas->Font->Color = clLtGray;
					if( Gleich( tag, "MAROON", 6 ) ) pCanvas->Font->Color = clMaroon;
					if( Gleich( tag, "MEDGRAY", 7 ) ) pCanvas->Font->Color = clMedGray;
					if( Gleich( tag, "MONEYGREEN", 10 ) ) pCanvas->Font->Color = clMoneyGreen;
					if( Gleich( tag, "NAVY", 4 ) ) pCanvas->Font->Color = clNavy;
					if( Gleich( tag, "OLIVE", 5 ) ) pCanvas->Font->Color = clOlive;
					if( Gleich( tag, "PURPLE", 6 ) ) pCanvas->Font->Color = clPurple;
					if( Gleich( tag, "RED", 3 ) ) pCanvas->Font->Color = clRed;
					if( Gleich( tag, "SILVER", 6 ) ) pCanvas->Font->Color = clSilver;
					if( Gleich( tag, "SKYBLUE", 7 ) ) pCanvas->Font->Color = clSkyBlue;
					if( Gleich( tag, "TEAL", 4 ) ) pCanvas->Font->Color = clTeal;
					if( Gleich( tag, "WHITE", 5 ) ) pCanvas->Font->Color = clWhite;
					if( Gleich( tag, "YELLOW", 6 ) ) pCanvas->Font->Color = clYellow;
				}
				if( Gleich( tag, "/COLOR", 6 ) )
				{
					pCanvas->Font->Color = OrgColor;
				}
				if( Gleich( tag, "BACKGROUND=", 11 ) )
				{
					tag += 11;
					if( Gleich( tag, "AQUA", 4 ) ) pCanvas->Brush->Color = clAqua;
					if( Gleich( tag, "BLACK", 5 ) ) pCanvas->Brush->Color = clBlack;
					if( Gleich( tag, "BLUE", 4 ) ) pCanvas->Brush->Color = clBlue;
					if( Gleich( tag, "CREAM", 0 ) ) pCanvas->Brush->Color = clCream;
					if( Gleich( tag, "DKGRAY", 6 ) ) pCanvas->Brush->Color = clDkGray;
					if( Gleich( tag, "FUCHSIA",7 ) ) pCanvas->Brush->Color = clFuchsia;
					if( Gleich( tag, "GRAY", 4 ) ) pCanvas->Brush->Color = clGray;
					if( Gleich( tag, "GREEN", 5 ) ) pCanvas->Brush->Color = clGreen;
					if( Gleich( tag, "LIME", 4 ) ) pCanvas->Brush->Color = clLime;
					if( Gleich( tag, "LTGRAY", 6 ) ) pCanvas->Brush->Color = clLtGray;
					if( Gleich( tag, "MAROON", 6 ) ) pCanvas->Brush->Color = clMaroon;
					if( Gleich( tag, "MEDGRAY", 7 ) ) pCanvas->Brush->Color = clMedGray;
					if( Gleich( tag, "MONEYGREEN", 10 ) ) pCanvas->Brush->Color = clMoneyGreen;
					if( Gleich( tag, "NAVY", 4 ) ) pCanvas->Brush->Color = clNavy;
					if( Gleich( tag, "OLIVE", 5 ) ) pCanvas->Brush->Color = clOlive;
					if( Gleich( tag, "PURPLE", 6 ) ) pCanvas->Brush->Color = clPurple;
					if( Gleich( tag, "RED", 3 ) ) pCanvas->Brush->Color = clRed;
					if( Gleich( tag, "SILVER", 6 ) ) pCanvas->Brush->Color = clSilver;
					if( Gleich( tag, "SKYBLUE", 7 ) ) pCanvas->Brush->Color = clSkyBlue;
					if( Gleich( tag, "TEAL", 4 ) ) pCanvas->Brush->Color = clTeal;
					if( Gleich( tag, "WHITE", 5 ) ) pCanvas->Brush->Color = clWhite;
					if( Gleich( tag, "YELLOW", 6 ) ) pCanvas->Brush->Color = clYellow;
				}
				if( Gleich( tag, "/BACKGROUND", 11 ) )
				{
					pCanvas->Brush->Color = OrgBg;
				}

				if( *sep==';' )
					sep++;

				tag = sep;
			}
		}
		if( !next )
			break;

		line = next;
	}

	Rect.Left = p;
	pCanvas->FillRect( Rect );

	pCanvas->Font->Color = OrgColor;
	pCanvas->Brush->Color = OrgBg;
  	//if( setfont ) pCanvas->Font->Name = "Arial";
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::FindListClick(TObject *Sender)
{
	CString LineNr, Waste;
	if( FindList->ItemIndex >= 0 )
	{
		CString S = FindList->Items->Strings[FindList->ItemIndex];
		StrSplit( S, ':', LineNr, Waste );
		int lnr = LineNr.ToInt();
		LogEntry * Line = FirstLine;
		while( Line )
		{
			if( Line->Line >= lnr )
			{
				ScrollV->Position = Line->LineIdx;
				PaintBoxPaint( Sender );
				ScrollV->SetFocus();
				return;
			}
			Line = Line->NextLine;
		}
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::FindListKeyPress(TObject *Sender, char &Key)
{
	FindListClick(Sender);
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnSelectClick(TObject *Sender)
{
	if( SearchFolderDialog->Execute() )
	{
		txtSearchPath->Text = SearchFolderDialog->FileName;
	}
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnFindInFilesClick(TObject *Sender)
{
	SearchStatus->btnOK->Caption = "Abort";
	SearchStatus->Show();
	SearchStatus->Aborted = false;
	BaseDir = txtSearchPath->Text;
	FSearchString = txtSearch->Text;
	FileList->Items->Clear();
	FileList->Items->BeginUpdate();
	double t0 = Now();
	int found = SearchFolder( BaseDir, "", FSearchString.UpperCase().c_str(), FileList->Items, chkSub->Checked );
	double t1 = Now();
	FileList->Items->EndUpdate();
	SearchStatus->Close();
	statusPanel->Caption = "Search finished, " + CString(found) + " files found in " + FormatDateTime( "nn:ss.zzz", t1 - t0 );
	MessageBeep(0);
}
//---------------------------------------------------------------------------
int TMainForm::SearchFolder(
	CString BaseFolder,
	CString SubFolder,
	char * pat,
	TStrings * List,
	bool SubDir )
{
	Application->ProcessMessages();

	// search directories
	int found = 0;
	TSearchRec sr;
	int iAttributes = faAnyFile;
	if (FindFirst(BaseFolder+"\\" + SubFolder + "*.*", iAttributes, sr) == 0)
	{
		do
		{
			if( !(bool)(sr.Attr&faDirectory) )
			{
				CString ext = ExtractFileExt( sr.Name );
				ext = ext.UpperCase();
				if( ( ext == ".LOG" ) )
				{
					char * buf;
					try
					{
						CString FN = BaseFolder+"\\"+SubFolder+sr.Name;
						FILE * TheFile = fopen(FN.c_str(), "rt");
						if( TheFile )
						{
							SearchStatus->Label1->Caption = FN;
							Application->ProcessMessages();
							buf = new char[ sr.Size + 1 ];
							memset( buf, 0, sr.Size + 1 );
							fread( buf, sr.Size +1, 1, TheFile );
							AnsiStrUpper( buf );
							if( patpos( buf, pat ) )
							{
								List->Add( SubFolder+sr.Name );
								found++;
							}
							delete [] buf;
						}
						fclose(TheFile);
					}
					catch( Exception &E )
					{
						ShowMessage( "Search error: "+E.Message );
						break;
					}
				}
			}
		} while ((FindNext(sr) == 0) && !SearchStatus->Aborted);
		FindClose(sr);
	}

	if( SubDir )
	{
		int iAttributes = faDirectory | faAnyFile;
		if (FindFirst(BaseFolder+"\\" + SubFolder + "*.*", iAttributes, sr) == 0)
		{
			do
			{
				if( ((bool)(sr.Attr&faDirectory)) && ((sr.Name!=".") && (sr.Name!="..")) )
				{
					try
					{
						CString NewSubFolder = SubFolder + sr.Name + "\\";
						int subfound = SearchFolder( BaseFolder, NewSubFolder, pat, List, SubDir );
						if( subfound )
							found += subfound;
					}
					catch( Exception &E )
					{
						ShowMessage( "Search Folder error: " + E.Message );
						break;
					}
				}
			} while ((FindNext(sr) == 0) && !SearchStatus->Aborted);
			FindClose(sr);
		}
	}
	return found;
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::FileListClick(TObject *Sender)
{
	// load corresponding file and search again within file
	CString LineNr, Waste;
	if( FileList->ItemIndex >= 0 )
	{
		CString S = FileList->Items->Strings[FileList->ItemIndex];
		if( !patmatch( S.c_str(), "[A-Z]:*", false) && (S.SubString(1,2)!="\\\\") )
			S = BaseDir + "\\" + S;

		LoadLogFile( S );
		txtSearch->Text = FSearchString;
		if( txtSearch->Text != "" )
		{
			btnFindAllClick(Sender);
			btnSearchClick(Sender);
		}
	}
}
//---------------------------------------------------------------------------


void __fastcall TMainForm::btnSyntaxClick(TObject *Sender)
{
  	frmSyntax->Show();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::DropWatch1FilesDropped(TObject *Sender, int X,
      int Y, TStringList *Files)
{
	// load dropped files
	FSearchString = "";
	FileList->Items->Text = Files->Text;
	FileList->ItemIndex = 0;
	FileListClick( Sender );
	if( Files->Count > 1 )
		pnlSearch->Width = 200;
}
//---------------------------------------------------------------------------


void __fastcall TMainForm::btnExceptionsClick(TObject *Sender)
{
	if( pnlSearch->Width == 0 )
		pnlSearch->Width = 400;

	txtSearch->Text = "<exception>";
	btnFindAllClick( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnWarningsClick(TObject *Sender)
{
	if( pnlSearch->Width == 0 )
		pnlSearch->Width = 400;

	txtSearch->Text = "<warning>";
	btnFindAllClick( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnErrorClick(TObject *Sender)
{
	if( pnlSearch->Width == 0 )
		pnlSearch->Width = 400;

	txtSearch->Text = "error";
	btnFindAllClick( Sender );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::chkIgnoreClick(TObject *Sender)
{
	FilterLogfile();
	PaintBoxPaint( Sender );
	ScrollV->SetFocus();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Windows1Click(TObject *Sender)
{
	SetStyle( "Windows" );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Windows101Click(TObject *Sender)
{
	SetStyle( "Windows10" );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Carbon1Click(TObject *Sender)
{
	SetStyle( "Carbon" );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Copper1Click(TObject *Sender)
{
	SetStyle( "Copper" );
}
//---------------------------------------------------------------------------

void TMainForm::SetStyle( CString style )
{
	TStyleManager::TrySetStyle( style );

	TRegistry* reg = new TRegistry( KEY_WRITE );
	reg->RootKey = HKEY_CURRENT_USER;
	bool openResult = reg->OpenKey( "Software\\Tecan\\LogView\\", true );
	if( openResult )
		reg->WriteString( "Style", style );

	reg->CloseKey();
	reg->Free();
}
void __fastcall TMainForm::followTimerTimer(TObject *Sender)
{
	if( !chkFollow->Checked )
		return;

	if( _loading )
		return;

	if( LoadedLogFile == "" )
		return;

	LoadLogFile( LoadedLogFile, lastFilePosition );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::btnEndClick(TObject *Sender)
{
	if( _loading )
		return;

	if( LoadedLogFile == "" )
		return;

	int Height     = PaintBox->Height;
	int LineHeight = PaintBox->Canvas->TextHeight( "Xy" );
	int newPos     = ScrollV->Max - ( Height / LineHeight ) + 2;
	if( newPos < ScrollV->Min )
		return;

	ScrollV->Position = newPos;
	chkFollow->Checked = true;
	PaintBoxPaint( Sender );

	ScrollV->SetFocus();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::chkFollowClick(TObject *Sender)
{
	if( !chkFollow->Checked )
		ledActive->State = lsOFF;
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Name1Click(TObject *Sender)
{
	PaintBoxPaint( 0 );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Number1Click(TObject *Sender)
{
	PaintBoxPaint( 0 );
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::PaintBoxClick(TObject *Sender)
{
	ScrollV->SetFocus();
}
//---------------------------------------------------------------------------

void __fastcall TMainForm::Amakrits1Click(TObject *Sender)
{
	SetStyle( "Charcoal Dark Slate" );
}
//---------------------------------------------------------------------------

