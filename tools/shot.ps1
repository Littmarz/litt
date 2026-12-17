# Снимок области вокруг острова: shot.ps1 файл.png [x y w h]
param([string]$out,[int]$x=1400,[int]$y=0,[int]$w=640,[int]$h=330)
Add-Type -AssemblyName System.Drawing
$b=New-Object Drawing.Bitmap $w,$h
$g=[Drawing.Graphics]::FromImage($b);$g.CopyFromScreen($x,$y,0,0,$b.Size);$b.Save($out);$g.Dispose()
