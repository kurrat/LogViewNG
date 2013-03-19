//---------------------------------------------------------------------------

#ifndef SearchStatusFormH
#define SearchStatusFormH
//---------------------------------------------------------------------------
#include <Classes.hpp>
#include <Controls.hpp>
#include <StdCtrls.hpp>
#include <Forms.hpp>
//---------------------------------------------------------------------------
class TSearchStatus : public TForm
{
__published:	// Von der IDE verwaltete Komponenten
        TLabel *Label1;
        TButton *btnOK;
        TLabel *Label2;
        TLabel *Label3;
        void __fastcall btnOKClick(TObject *Sender);
private:	// Anwender-Deklarationen
public:		// Anwender-Deklarationen
        __fastcall TSearchStatus(TComponent* Owner);
        bool Aborted;
};
//---------------------------------------------------------------------------
extern PACKAGE TSearchStatus *SearchStatus;
//---------------------------------------------------------------------------
#endif
