# Gera "Speed Racer.exe" usando o compilador que ja vem no Windows.
param([string]$Saida = (Join-Path $PSScriptRoot 'Speed Racer.exe'))
$ErrorActionPreference = 'Stop'
$net = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$src = Join-Path $PSScriptRoot 'src'
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition ([IO.File]::ReadAllText("$src\Emblema.cs"))
[Largada.Emblem]::SaveIcon("$src\icone.ico", "$PSScriptRoot\imagens\logo.png")
& "$net\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /codepage:65001 /warn:4 `
    "/out:$Saida" "/win32icon:$src\icone.ico" "/resource:$src\Janela.xaml,Largada.Janela.xaml" `
    /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:Microsoft.VisualBasic.dll /r:System.IO.Compression.dll "/r:$net\System.Xaml.dll" `
    "/r:$net\WPF\WindowsBase.dll" "/r:$net\WPF\PresentationCore.dll" "/r:$net\WPF\PresentationFramework.dll" "/r:$net\WPF\UIAutomationTypes.dll" `
    "$src\Lingua.cs" "$src\Palavras.cs" "$src\Nucleo.cs" "$src\Controles.cs" "$src\Texturas.cs" "$src\Baixar.cs" "$src\Atualizar.cs" "$src\Visual.cs" "$src\Emblema.cs" "$src\Icones.cs" "$src\Janela.cs" "$src\Analise.cs" "$src\Janelinha.cs" "$src\JanelaDoJogo.cs" "$src\Navegacao.cs"
exit $LASTEXITCODE