//---------------------------------------------------------------------------

#ifndef MainH
#define MainH
#include "drwatch.hpp"
#include "mLED.hpp"
#include <System.Classes.hpp>
#include <Vcl.Buttons.hpp>
#include <Vcl.CheckLst.hpp>
#include <Vcl.ComCtrls.hpp>
#include <Vcl.Controls.hpp>
#include <Vcl.Dialogs.hpp>
#include <Vcl.ExtCtrls.hpp>
#include <Vcl.Graphics.hpp>
#include <Vcl.Menus.hpp>
#include <Vcl.StdCtrls.hpp>
#include "drwatch.hpp"
#include "mLED.hpp"
#include <System.Classes.hpp>
#include <Vcl.Buttons.hpp>
#include <Vcl.CheckLst.hpp>
#include <Vcl.ComCtrls.hpp>
#include <Vcl.Controls.hpp>
#include <Vcl.Dialogs.hpp>
#include <Vcl.ExtCtrls.hpp>
#include <Vcl.Graphics.hpp>
#include <Vcl.Menus.hpp>
#include <Vcl.StdCtrls.hpp>
//---------------------------------------------------------------------------
#include <Classes.hpp>
#include <Controls.hpp>
#include <StdCtrls.hpp>
#include <Forms.hpp>
#include <ComCtrls.hpp>
#include <Dialogs.hpp>
#include <ExtCtrls.hpp>
#include <Menus.hpp>
#include "LogEntryUnit.h"
#include "DStore.h"
#include <CheckLst.hpp>
#include <Buttons.hpp>
#include "drwatch.hpp"
#include "mLED.hpp"
#include <Vcl.Graphics.hpp>
//---------------------------------------------------------------------------
class TMainForm : public TForm
{
__published:	// Von der IDE verwaltete Komponenten
        TPanel *Panel1;
        TPanel *Panel2;
        TSplitter *Splitter1;
        TMainMenu *MainMenu;
        TMenuItem *File1;
        TMenuItem *Save;
        TMenuItem *N1;
        TMenuItem *Exit;
        TMenuItem *Open;
        TSaveDialog *SaveDialog;
		TPanel *statusPanel;
        TPanel *Panel4;
        TScrollBar *ScrollH;
        TScrollBar *ScrollV;
        TMenuItem *Thread1;
        TMenuItem *SelectAll1;
        TMenuItem *SelectNone1;
        TMenuItem *RevertSelection1;
        TTimer *StartUp;
        TButton *btnAll;
        TButton *btnNone;
        TButton *btnReverse;
        TEdit *txtSearch;
        TButton *btnSearch;
        TButton *btnSearchNext;
        TButton *btnUserLogStyles;
        TPanel *Panel5;
        TSplitter *Splitter2;
        TPanel *Panel6;
        TCheckListBox *ThreadBox;
        TPanel *Panel7;
        TPanel *Panel8;
        TCheckListBox *StyleBox;
        TButton *btnSerachBar;
        TPanel *pnlSearch;
        TSplitter *Splitter3;
        TPanel *Panel9;
        TButton *btnFindAll;
        TButton *btnFindInFiles;
        TEdit *txtSearchPath;
        TButton *btnSelect;
        TListBox *FindList;
        TSplitter *Splitter4;
        TListBox *FileList;
        TCheckBox *chkSub;
        TButton *btnSyntax;
		TBitBtn *btnExceptions;
		TBitBtn *btnWarnings;
		TBitBtn *btnError;
		TCheckBox *chkIgnore;
		TProgressBar *Progress;
		TFileOpenDialog *OpenDialog;
		TFileOpenDialog *SearchFolderDialog;
		TMenuItem *Style1;
		TMenuItem *Windows1;
		TMenuItem *Windows101;
		TMenuItem *Carbon1;
		TMenuItem *Copper1;
		TDropWatch *DropWatch1;
		TCheckBox *chkFollow;
		TTimer *followTimer;
		TPaintBox *PaintBox;
		TmLED *ledActive;
		TBitBtn *btnEnd;
	TMenuItem *CharMode1;
	TMenuItem *Name1;
	TMenuItem *Number1;
	TMenuItem *Amakrits1;

        void __fastcall OpenClick(TObject *Sender);
        void __fastcall FormCreate(TObject *Sender);
        void __fastcall FormDestroy(TObject *Sender);
        void __fastcall SaveClick(TObject *Sender);
        void __fastcall PaintBoxPaint(TObject *Sender);
        void __fastcall ScrollVChange(TObject *Sender);
        void __fastcall ThreadBoxClickCheck(TObject *Sender);
        void __fastcall SelectAll1Click(TObject *Sender);
        void __fastcall SelectNone1Click(TObject *Sender);
        void __fastcall RevertSelection1Click(TObject *Sender);
        void __fastcall ExitClick(TObject *Sender);
        void __fastcall StartUpTimer(TObject *Sender);
        void __fastcall ScrollHChange(TObject *Sender);
        void __fastcall btnSearchClick(TObject *Sender);
        void __fastcall btnSearchNextClick(TObject *Sender);
        void __fastcall txtSearchKeyPress(TObject *Sender, char &Key);
        void __fastcall btnUserLogStylesClick(TObject *Sender);
        void __fastcall StyleBoxClickCheck(TObject *Sender);
        void __fastcall btnSerachBarClick(TObject *Sender);
        void __fastcall btnFindAllClick(TObject *Sender);
        void __fastcall FindListDrawItem(TWinControl *Control, int Index,
          TRect &Rect, TOwnerDrawState State);
        void __fastcall FindListClick(TObject *Sender);
        void __fastcall FindListKeyPress(TObject *Sender, char &Key);
        void __fastcall btnSelectClick(TObject *Sender);
        void __fastcall btnFindInFilesClick(TObject *Sender);
        void __fastcall FileListClick(TObject *Sender);
        void __fastcall btnSyntaxClick(TObject *Sender);
		void __fastcall DropWatch1FilesDropped(TObject *Sender, int X,
		  int Y, TStringList *Files);

	void __fastcall btnExceptionsClick(TObject *Sender);
	void __fastcall btnWarningsClick(TObject *Sender);
	void __fastcall btnErrorClick(TObject *Sender);
	void __fastcall chkIgnoreClick(TObject *Sender);
	void __fastcall Windows1Click(TObject *Sender);
	void __fastcall Windows101Click(TObject *Sender);
	void __fastcall Carbon1Click(TObject *Sender);
	void __fastcall Copper1Click(TObject *Sender);
	void __fastcall followTimerTimer(TObject *Sender);
	void __fastcall btnEndClick(TObject *Sender);
	void __fastcall chkFollowClick(TObject *Sender);
	void __fastcall Name1Click(TObject *Sender);
	void __fastcall Number1Click(TObject *Sender);
	void __fastcall PaintBoxClick(TObject *Sender);
	void __fastcall Amakrits1Click(TObject *Sender);

private:	// Anwender-Deklarationen
        TWndMethod _orgwinproc;
        LogEntry * LogData;
        LogEntry * FindLine;
        LogEntry * LastTopLine;
        LogEntry * FirstLine;
        CString Header;
        CString Footer;
        CString StyleFile;
        DataStore * LogStyles;
        DataStore * Threads;
        DataStore * ThreadNames;
        TStringList * IgnoreStyles;
        CString BaseDir;
        CString FSearchString;
		CString LoadedLogFile;
		bool _loading;
		bool DoIgnoreStyle;
		int maxlinelength;

		int lastFilePosition;
		int readBytes;
		int lineno;
		DWORD CRC;

		bool GeminiCheck;
		bool IsGemini;

		LogEntry * lastLogEntry;

		void ClearList();
		LogEntry * AddEntry(
			LogEntry * Base,
			int Line,
			int Thread,
			CString Time,
			CString& Message,
			bool CRCOK,
			CString ThreadName );

		void PrepareEdit(TStringList * SL);
		void PrepareThreadList();
		void PrepareIgnoreList();
		void FilterLogfile();
		void LoadLogFile( CString FileName, unsigned int offset = 0 );
		CString __fastcall FormatMessage( CString &Msg );

		void __fastcall LogListDrawItem(
			TCanvas *Control,
			LogEntry * Line,
			CString &ThreadName,
			int FirstChar,
			TRect &Rect );

		void CreateLogStyles();
		void __fastcall SubClassWndProc(Messages::TMessage &Message);

		int SearchFolder(
			CString BaseFolder,
			CString SubFolder,
			char * pat,
			TStrings * List,
			bool SubDir );

		void SetSearchPath( CString FN );
		void SetStyle( CString style );
		CString getAsciiCode( UINT code );

public:		// Anwender-Deklarationen
        __fastcall TMainForm(TComponent* Owner);
};
//---------------------------------------------------------------------------
extern PACKAGE TMainForm *MainForm;
//---------------------------------------------------------------------------
#endif
