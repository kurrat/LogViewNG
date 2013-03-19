//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop

#include "SearchStatusForm.h"
//---------------------------------------------------------------------------
#pragma package(smart_init)
#pragma resource "*.dfm"
TSearchStatus *SearchStatus;
//---------------------------------------------------------------------------
__fastcall TSearchStatus::TSearchStatus(TComponent* Owner)
        : TForm(Owner)
{
}
//---------------------------------------------------------------------------
void __fastcall TSearchStatus::btnOKClick(TObject *Sender)
{
  Aborted = true;
  Hide();
}
//---------------------------------------------------------------------------
