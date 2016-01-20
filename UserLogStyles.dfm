object UsrLogForm: TUsrLogForm
  Left = 95
  Top = 117
  Caption = 'User Log Styles'
  ClientHeight = 421
  ClientWidth = 609
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  OldCreateOrder = False
  PixelsPerInch = 96
  TextHeight = 13
  object Panel1: TPanel
    Left = 0
    Top = 349
    Width = 609
    Height = 72
    Align = alBottom
    TabOrder = 0
    object Label1: TLabel
      Left = 96
      Top = 8
      Width = 482
      Height = 13
      Caption = 
        'Valid Colors: AQUA  BLACK  BLUE  DKGRAY  FUCHSIA  GRAY  GREEN  L' +
        'IME  LTGRAY  MAROON'
    end
    object Label2: TLabel
      Left = 160
      Top = 24
      Width = 314
      Height = 13
      Caption = 'NAVY  OLIVE  PURPLE  RED  SILVER  TEAL  WHITE  YELLOW'
    end
    object Label3: TLabel
      Left = 96
      Top = 48
      Width = 265
      Height = 13
      Caption = 'Valid Styles: BOLD  ITALIC  UNDERLINE  STRIKEOUT'
    end
    object btnOK: TButton
      Left = 8
      Top = 8
      Width = 75
      Height = 25
      Caption = 'OK'
      ModalResult = 1
      TabOrder = 0
    end
    object btnCancel: TButton
      Left = 8
      Top = 40
      Width = 75
      Height = 25
      Caption = 'Cancel'
      ModalResult = 2
      TabOrder = 1
    end
  end
  object Memo1: TMemo
    Left = 0
    Top = 0
    Width = 609
    Height = 349
    Align = alClient
    Font.Charset = ANSI_CHARSET
    Font.Color = clWindowText
    Font.Height = -16
    Font.Name = 'Courier New'
    Font.Style = []
    Lines.Strings = (
      'Debug<color=maroon;style=italic;/background>')
    ParentFont = False
    ScrollBars = ssVertical
    TabOrder = 1
  end
end
