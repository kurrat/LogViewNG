//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop
#include <Vcl.Styles.hpp>
#include <Vcl.Themes.hpp>
USEFORM("Main.cpp", MainForm);
USEFORM("UserLogStyles.cpp", UsrLogForm);
USEFORM("Syntax.cpp", frmSyntax);
USEFORM("SearchStatusForm.cpp", SearchStatus);
//---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	try
	{
		Application->Initialize();
		TStyleManager::TrySetStyle("Windows10");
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

	return 0;
}
//---------------------------------------------------------------------------
