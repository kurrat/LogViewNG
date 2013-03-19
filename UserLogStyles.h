//---------------------------------------------------------------------------

#ifndef UserLogStylesH
#define UserLogStylesH
//---------------------------------------------------------------------------
#include <Classes.hpp>
#include <Controls.hpp>
#include <StdCtrls.hpp>
#include <Forms.hpp>
#include <ExtCtrls.hpp>
//---------------------------------------------------------------------------
class TUsrLogForm : public TForm
{
__published:	// Von der IDE verwaltete Komponenten
        TPanel *Panel1;
        TButton *btnOK;
        TButton *btnCancel;
        TMemo *Memo1;
        TLabel *Label1;
        TLabel *Label2;
        TLabel *Label3;
private:	// Anwender-Deklarationen
public:		// Anwender-Deklarationen
        __fastcall TUsrLogForm(TComponent* Owner);
};
//---------------------------------------------------------------------------
extern PACKAGE TUsrLogForm *UsrLogForm;
//---------------------------------------------------------------------------
#endif
