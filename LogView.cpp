//---------------------------------------------------------------------------

#include <vcl.h>
#include "SawfishAppHook.h"
#pragma hdrstop
USERES("LogView.res");
USEFORM("Main.cpp", MainForm);
USEUNIT("LogEntryUnit.cpp");
USEUNIT("D:\MyLib\DStore.cpp");
USEUNIT("D:\MyLib\Utilities.cpp");
USEUNIT("D:\MyLib\ZLib.pas");
USEUNIT("D:\MyLib\CheckSum.cpp");
USEFORM("UserLogStyles.cpp", UsrLogForm);
USEFORM("Syntax.cpp", frmSyntax);
USEFORM("SearchStatusForm.cpp", SearchStatus);
USEUNIT("D:\MyLib\SawfishAppHook.cpp");
USEUNIT("D:\MyLib\SawfishCaption.cpp");
USEUNIT("D:\MyLib\SawfishManager.cpp");
//---------------------------------------------------------------------------
WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
        // SawfishAppHook::InstallHook();

        try
        {
                 Application->Initialize();
                 Application->CreateForm(__classid(TMainForm), &MainForm);
                 Application->CreateForm(__classid(TUsrLogForm), &UsrLogForm);
                 Application->CreateForm(__classid(TfrmSyntax), &frmSyntax);
                 Application->CreateForm(__classid(TSearchStatus), &SearchStatus);
                 Application->Run();
        }
        catch (Exception &exception)
        {
                 Application->ShowException(&exception);
        }

        // SawfishAppHook::RemoveHook();
        return 0;
}
//---------------------------------------------------------------------------
