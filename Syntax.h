//---------------------------------------------------------------------------

#ifndef SyntaxH
#define SyntaxH
//---------------------------------------------------------------------------
#include <Classes.hpp>
#include <Controls.hpp>
#include <StdCtrls.hpp>
#include <Forms.hpp>
//---------------------------------------------------------------------------
class TfrmSyntax : public TForm
{
__published:	// Von der IDE verwaltete Komponenten
        TMemo *Memo1;
private:	// Anwender-Deklarationen
public:		// Anwender-Deklarationen
        __fastcall TfrmSyntax(TComponent* Owner);
};
//---------------------------------------------------------------------------
extern PACKAGE TfrmSyntax *frmSyntax;
//---------------------------------------------------------------------------
#endif
