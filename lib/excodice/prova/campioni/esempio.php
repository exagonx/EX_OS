<!DOCTYPE html>
<html>
<head><title>Prova</title></head>
<body id="corpo" class="pagina scura">
<?php
include 'inc/funzioni.php';
define('VERSIONE', '1.0');
const LIMITE = 10;
$utente = "Mario";
$conto = new Conto(100);

class Conto {
    private float $saldo = 0;
    public $nome;
    public function __construct(float $iniziale) { $this->saldo = $iniziale; }
    public function versa(float $quanto, string $nota = ""): bool {
        $this->saldo += $quanto; // add
        return true;
    }
}

function saluta(string $chi, int $volte = 1) {
    $frase = "Ciao $chi";
    echo htmlspecialchars($frase);
}
?>
<p class="pagina">Ciao <?= $utente ?></p>
<script>
function apri(dove) { var x = 1; return x; }
const PASSO = 5;
</script>
</body>
</html>
