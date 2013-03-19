object frmSyntax: TfrmSyntax
  Left = 389
  Top = 269
  Width = 619
  Height = 353
  Caption = 'Search Syntax'
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  OldCreateOrder = False
  Position = poDefaultPosOnly
  PixelsPerInch = 96
  TextHeight = 13
  object Memo1: TMemo
    Left = 0
    Top = 0
    Width = 611
    Height = 326
    Align = alClient
    Font.Charset = DEFAULT_CHARSET
    Font.Color = clWindowText
    Font.Height = -13
    Font.Name = 'MS Sans Serif'
    Font.Style = []
    Lines.Strings = (
      
        'The search string can contain special wildchars as outlined belo' +
        'w:'
      ''
      '*'#9'can be zero to any number of any character'
      '?'#9'is exactly one character but can be any character'
      '[a-z]'#9'is exactly one character in the range a .. z'
      '[gGn]'#9'is exactly one character, either g or G or n'
      '[^a-z]'#9'is exactly one character which is not in the range a .. z'
      '[a-z|n]'#9'is exactly n characters in this case in the range a .. z'
      
        '[a-z|-n]'#9'is zero to n characters in this case in the range a .. ' +
        'z'
      
        '[a-z|n-]'#9'is minimum n characters with no upper limit in the rang' +
        'e a .. z'
      
        '[a-z|n-m]'#9'is minimum n characters and maximum m characters in th' +
        'e range a .. z'
      
        '[a-z|0-m|subpat]       if a-z appears at least 1 time, subpat mu' +
        'st is matched as well'
      
        '                                       otherwise subpat is ignor' +
        'ed'
      '\char'#9'is exaclty char e.g. \* specifies the character *'
      ''
      
        'E.g. if you search for "o?[Ww]*[^D]" in a file containing "Hello' +
        ' World" a positive match will be shown. '
      
        'or even more complex: "$[0-9|1-4|[.|0-1|[0-9|2]]]" would match "' +
        '$12" or "$12.45" but not "$12.4"'
      ''
      'You can of course also search for simple strings.')
    ParentFont = False
    TabOrder = 0
  end
end
