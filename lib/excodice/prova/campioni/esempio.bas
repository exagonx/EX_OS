#include "fbgfx.bi"
' a comment
Const LARGHEZZA = 640, ALTEZZA As Integer = 480
Type Punto
    x As Integer
    y As Integer
    Declare Sub Sposta(ByVal dx As Integer, ByVal dy As Integer)
End Type
Enum Colore
    Rosso
    Verde = 5
End Enum
Dim Shared conta As Integer
Dim p As Punto Ptr, nome As String
Dim As Double a, b
Declare Function Somma(ByVal a As Integer, ByVal b As Integer) As Integer

Function Somma(ByVal a As Integer, ByVal b As Integer) As Integer
    Dim risultato As Integer = a + b
    Return risultato
End Function

Sub Punto.Sposta(ByVal dx As Integer, ByVal dy As Integer)
    This.x += dx : This.y += dy
End Sub
Print "Ciao ""mondo"""; Somma(1, 2) REM fine
/' block
   comment '/
