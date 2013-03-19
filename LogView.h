//---------------------------------------------------------------------------

#ifndef LogViewH
#define LogViewH
//---------------------------------------------------------------------------
#include <Classes.hpp>
#include <Controls.hpp>
#include <StdCtrls.hpp>
#include <Forms.hpp>
#include <ComCtrls.hpp>
#include <Dialogs.hpp>
#include <ExtCtrls.hpp>
#include <Menus.hpp>
//---------------------------------------------------------------------------
class TForm1 : public TForm
{
__published:	// Von der IDE verwaltete Komponenten
        TPanel *Panel1;
        TPanel *Panel2;
        TStatusBar *StatusBar1;
        TSplitter *Splitter1;
        TRichEdit *Editor;
        TMainMenu *MainMenu;
        TMenuItem *File1;
        TMenuItem *Save;
        TMenuItem *N1;
        TMenuItem *Exit;
        TMenuItem *Open;
        TOpenDialog *OpenDialog;
        void __fastcall OpenClick(TObject *Sender);
private:	// Anwender-Deklarationen
public:		// Anwender-Deklarationen
        __fastcall TForm1(TComponent* Owner);
};
//---------------------------------------------------------------------------
extern PACKAGE TForm1 *Form1;
//---------------------------------------------------------------------------
#endif
