package prova;
import java.util.List;

@SuppressWarnings("unchecked")
public class Esempio extends Base implements Runnable {
    private int contatore = 0;
    protected List<String> nomi;
    public static final String NOME = "esempio";

    public Esempio(int iniziale) { contatore = iniziale; }

    @Override
    public void run() {
        int locale = 3;
        String testo = """
            un blocco
            di testo""";
    }

    public int somma(int a, int b) throws Exception {
        return a + b;
    }
}
interface Forma { double area(); }
enum Giorno { LUNEDI, MARTEDI }
