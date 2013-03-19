object MainForm: TMainForm
  Left = 186
  Top = 241
  Width = 1024
  Height = 688
  Caption = 'Pegasus Logfile Viewer'
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  Menu = MainMenu
  OldCreateOrder = False
  Position = poDefaultPosOnly
  Scaled = False
  OnCreate = FormCreate
  OnDestroy = FormDestroy
  PixelsPerInch = 96
  TextHeight = 13
  object Splitter1: TSplitter
    Left = 120
    Top = 41
    Width = 3
    Height = 573
    Cursor = crHSplit
    Color = clHighlight
    ParentColor = False
  end
  object Splitter3: TSplitter
    Left = 813
    Top = 41
    Width = 3
    Height = 573
    Cursor = crHSplit
    Align = alRight
    Color = clHighlight
    ParentColor = False
  end
  object Panel1: TPanel
    Left = 0
    Top = 0
    Width = 1016
    Height = 41
    Align = alTop
    TabOrder = 0
    object btnAll: TButton
      Left = 8
      Top = 8
      Width = 33
      Height = 25
      Caption = 'all'
      TabOrder = 0
      OnClick = SelectAll1Click
    end
    object btnNone: TButton
      Left = 40
      Top = 8
      Width = 33
      Height = 25
      Caption = 'none'
      TabOrder = 1
      OnClick = SelectNone1Click
    end
    object btnReverse: TButton
      Left = 72
      Top = 8
      Width = 49
      Height = 25
      Caption = 'reverse'
      TabOrder = 2
      OnClick = RevertSelection1Click
    end
    object txtSearch: TEdit
      Left = 224
      Top = 8
      Width = 433
      Height = 21
      TabOrder = 3
      OnKeyPress = txtSearchKeyPress
    end
    object btnSearch: TButton
      Left = 662
      Top = 8
      Width = 65
      Height = 25
      Caption = 'find'
      TabOrder = 4
      OnClick = btnSearchClick
    end
    object btnSearchNext: TButton
      Left = 726
      Top = 8
      Width = 65
      Height = 25
      Caption = 'find next'
      TabOrder = 5
      OnClick = btnSearchNextClick
    end
    object btnUserLogStyles: TButton
      Left = 136
      Top = 8
      Width = 75
      Height = 25
      Caption = 'Style Def'
      TabOrder = 6
      OnClick = btnUserLogStylesClick
    end
    object btnSerachBar: TButton
      Left = 790
      Top = 8
      Width = 65
      Height = 25
      Caption = 'search'
      TabOrder = 7
      OnClick = btnSerachBarClick
    end
    object btnSyntax: TButton
      Left = 862
      Top = 8
      Width = 83
      Height = 25
      Caption = 'search syntax'
      TabOrder = 8
      OnClick = btnSyntaxClick
    end
  end
  object Panel2: TPanel
    Left = 0
    Top = 41
    Width = 120
    Height = 573
    Align = alLeft
    Caption = 'Panel2'
    TabOrder = 1
    object Splitter2: TSplitter
      Left = 1
      Top = 427
      Width = 118
      Height = 3
      Cursor = crVSplit
      Align = alBottom
    end
    object Panel5: TPanel
      Left = 1
      Top = 430
      Width = 118
      Height = 142
      Align = alBottom
      Caption = 'Panel5'
      TabOrder = 0
      object Panel8: TPanel
        Left = 1
        Top = 1
        Width = 116
        Height = 24
        Align = alTop
        Caption = 'Ignore Style'
        TabOrder = 0
      end
      object StyleBox: TCheckListBox
        Left = 1
        Top = 25
        Width = 116
        Height = 116
        OnClickCheck = StyleBoxClickCheck
        Align = alClient
        ItemHeight = 13
        TabOrder = 1
      end
    end
    object Panel6: TPanel
      Left = 1
      Top = 1
      Width = 118
      Height = 426
      Align = alClient
      Caption = 'Panel6'
      TabOrder = 1
      object ThreadBox: TCheckListBox
        Left = 1
        Top = 25
        Width = 116
        Height = 400
        OnClickCheck = ThreadBoxClickCheck
        Align = alClient
        ItemHeight = 13
        TabOrder = 0
      end
      object Panel7: TPanel
        Left = 1
        Top = 1
        Width = 116
        Height = 24
        Align = alTop
        Caption = 'Thread List'
        TabOrder = 1
      end
    end
  end
  object Panel3: TPanel
    Left = 0
    Top = 614
    Width = 1016
    Height = 20
    Align = alBottom
    Caption = 'Panel3'
    TabOrder = 2
    object Progress: TProgressCyl
      Left = 1
      Top = 1
      Width = 1014
      Height = 18
      Align = alClient
      BackBorderColor = clBlack
      BackColor = clBtnFace
      BackStyle.IntensityRGB = 255
      BackStyle.Intensity = 4
      BackStyle.IntensityFactor = -1
      BackStyle.RangeRGB = 255
      BackStyle.ColorRGB = 255
      BackStyle.ColorFactor = -1
      BackStyle.LightAngle = -3
      BevelColor = clBtnFace
      BevelInner = bvRaised
      BevelOuter = bvLowered
      BevelWidth = 1
      BorderWidth = 0
      Color = clBtnFace
      CylinderEffect = ceMaximum
      Font.Charset = DEFAULT_CHARSET
      Font.Color = clBlack
      Font.Height = -12
      Font.Name = 'Arial'
      Font.Style = [fsBold]
      FontEffect = feShadowBottomRight
      FontOrientation = foLeftToRight
      FontShadowColor = clBtnFace
      ForeColor = clBlue
      ForeLineColor = clHighlight
      ForeStyle.IntensityRGB = 255
      ForeStyle.Intensity = 4
      ForeStyle.IntensityFactor = -1
      ForeStyle.RangeRGB = 255
      ForeStyle.ColorRGB = 255
      ForeStyle.ColorFactor = -1
      ForeStyle.LightAngle = -3
      Max = 100
      Orientation = pbHorizontal
      ParentFont = False
      Position = 0
      ProEffect = peCustom
      ShowText = True
      Text = '%'
      TextDone = 'finished'
      Step = 1
      StopAtMax = True
    end
  end
  object Panel4: TPanel
    Left = 123
    Top = 41
    Width = 690
    Height = 573
    Align = alClient
    TabOrder = 3
    object PaintBox: TPaintBox
      Left = 1
      Top = 1
      Width = 671
      Height = 555
      Align = alClient
      Color = clWhite
      Font.Charset = ANSI_CHARSET
      Font.Color = clWindowText
      Font.Height = -13
      Font.Name = 'Arial'
      Font.Style = []
      ParentColor = False
      ParentFont = False
      OnPaint = PaintBoxPaint
    end
    object ScrollH: TScrollBar
      Left = 1
      Top = 556
      Width = 688
      Height = 16
      Align = alBottom
      PageSize = 0
      TabOrder = 0
      OnChange = ScrollHChange
    end
    object ScrollV: TScrollBar
      Left = 672
      Top = 1
      Width = 17
      Height = 555
      Align = alRight
      Kind = sbVertical
      LargeChange = 20
      PageSize = 20
      TabOrder = 1
      OnChange = ScrollVChange
    end
  end
  object pnlSearch: TPanel
    Left = 816
    Top = 41
    Width = 200
    Height = 573
    Align = alRight
    TabOrder = 4
    object Splitter4: TSplitter
      Left = 1
      Top = 246
      Width = 198
      Height = 3
      Cursor = crVSplit
      Align = alBottom
      Color = clHighlight
      ParentColor = False
    end
    object Panel9: TPanel
      Left = 1
      Top = 1
      Width = 198
      Height = 72
      Align = alTop
      TabOrder = 0
      object btnFindAll: TButton
        Left = 7
        Top = 7
        Width = 65
        Height = 25
        Hint = 'find all occurencies in the current file'
        Caption = 'find all'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 0
        OnClick = btnFindAllClick
      end
      object btnFindInFiles: TButton
        Left = 71
        Top = 7
        Width = 65
        Height = 25
        Hint = 'find all files which contain the search string'
        Caption = 'find in files'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 1
        OnClick = btnFindInFilesClick
      end
      object txtSearchPath: TEdit
        Left = 8
        Top = 40
        Width = 153
        Height = 21
        TabOrder = 2
        Text = 'C:'
      end
      object btnSelect: TButton
        Left = 168
        Top = 39
        Width = 22
        Height = 25
        Hint = 'Select the path to look in'
        Caption = '?'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 3
        OnClick = btnSelectClick
      end
      object chkSub: TCheckBox
        Left = 144
        Top = 12
        Width = 97
        Height = 17
        Hint = 'search also in sub folders'
        Caption = 'sub'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 4
      end
    end
    object FindList: TListBox
      Left = 1
      Top = 249
      Width = 198
      Height = 323
      Align = alBottom
      ItemHeight = 13
      Style = lbOwnerDrawFixed
      TabOrder = 1
      OnClick = FindListClick
      OnDrawItem = FindListDrawItem
      OnKeyPress = FindListKeyPress
    end
    object FileList: TListBox
      Left = 1
      Top = 73
      Width = 198
      Height = 173
      Align = alClient
      ItemHeight = 13
      TabOrder = 2
      OnClick = FileListClick
    end
  end
  object MainMenu: TMainMenu
    Left = 264
    Top = 136
    object File1: TMenuItem
      Caption = 'File'
      object Open: TMenuItem
        Caption = 'Open'
        OnClick = OpenClick
      end
      object Save: TMenuItem
        Caption = 'Save as RTF'
        OnClick = SaveClick
      end
      object N1: TMenuItem
        Caption = '-'
      end
      object Exit: TMenuItem
        Caption = 'Exit'
        OnClick = ExitClick
      end
    end
    object Thread1: TMenuItem
      Caption = 'Thread'
      object SelectAll1: TMenuItem
        Caption = 'Select All'
        OnClick = SelectAll1Click
      end
      object SelectNone1: TMenuItem
        Caption = 'Select None'
        OnClick = SelectNone1Click
      end
      object RevertSelection1: TMenuItem
        Caption = 'Revert Selection'
        OnClick = RevertSelection1Click
      end
    end
  end
  object OpenDialog: TOpenDialog
    DefaultExt = 'log'
    FileName = '*.log'
    Filter = 'Logfiles|*.log'
    Title = 'Open Logfile'
    Left = 264
    Top = 176
  end
  object SaveDialog: TSaveDialog
    DefaultExt = 'rtf'
    FileName = '*.rtf'
    Filter = 'Rich Text Files|*.rtf'
    Title = 'Save formatted logfile'
    Left = 304
    Top = 176
  end
  object StartUp: TTimer
    OnTimer = StartUpTimer
    Left = 356
    Top = 129
  end
  object SearchFolderDialog: TPBFolderDialog
    Flags = [ShowPath]
    NewFolderVisible = True
    NewFolderEnabled = False
    LabelCaptions.Strings = (
      'Default=Current folder:'
      '0009=Current folder:'
      '0406=Valgt mappe:'
      '0407=Ausgewählter Ordner:'
      '0409=Current folder:'
      '0410=Cartella selezionata:'
      '0413=Huidige map'
      '0416=Pasta Atual:'
      '0807=Ausgewählter Ordner:'
      '0809=Current folder:'
      '0810=Cartella selezionata:'
      '0C07=Ausgewählter Ordner:'
      '0C09=Current folder:'
      '1007=Ausgewählter Ordner:'
      '1009=Current folder:'
      '1407=Ausgewählter Ordner:'
      '1409=Current folder:'
      '1809=Current folder:'
      '1C09=Current folder:'
      '2009=Current folder:'
      '2809=Current folder:'
      '2C09=Current folder:')
    NewFolderCaptions.Strings = (
      'Default=New folder'
      '0009=New folder'
      '0406=Ny mappe'
      '0407=Neuer Ordner'
      '0409=New folder'
      '0410=Nuova Cartella'
      '0413=Nieuwe map'
      '0416=Nova Pasta'
      '0807=Neuer Ordner'
      '0809=New folder'
      '0810=Nuova Cartella'
      '0C07=Neuer Ordner'
      '0C09=New folder'
      '1007=Neuer Ordner'
      '1009=New folder'
      '1407=Neuer Ordner'
      '1409=New folder'
      '1809=New folder'
      '1C09=New folder'
      '2009=New folder'
      '2809=New folder'
      '2C09=New folder')
    Left = 363
    Top = 185
  end
  object DropWatch1: TDropWatch
    WatchControl = FileList
    Enabled = True
    OnFilesDropped = DropWatch1FilesDropped
    Left = 531
    Top = 169
  end
  object DropWatch2: TDropWatch
    WatchControl = ThreadBox
    Enabled = True
    OnFilesDropped = DropWatch1FilesDropped
    Left = 499
    Top = 233
  end
end
