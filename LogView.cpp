//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop
USEFORM("Main.cpp", MainForm);
USEFORM("SearchStatusForm.cpp", SearchStatus);
USEFORM("Syntax.cpp", frmSyntax);
//---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	try
	{
		Application->Initialize();
		Application->Title = "Tecan Labwerx Log Viewer";
		Application->CreateForm(__classid(TMainForm), &MainForm);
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
