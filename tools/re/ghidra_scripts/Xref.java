import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;

// For each address arg, list the functions that reference it (callers / data refs).
public class Xref extends GhidraScript {
    public void run() throws Exception {
        for (String a : getScriptArgs()) {
            Address addr = currentProgram.getAddressFactory().getAddress(a);
            println("==== refs to " + a + " ====");
            ReferenceIterator it = currentProgram.getReferenceManager().getReferencesTo(addr);
            int k = 0;
            while (it.hasNext() && k < 200) {
                Reference r = it.next();
                Address from = r.getFromAddress();
                Function f = getFunctionContaining(from);
                println("  from " + from + "  " + r.getReferenceType()
                        + "  in " + (f == null ? "(nofunc)" : f.getName() + "@" + f.getEntryPoint()));
                k++;
            }
            if (k == 0) println("  (none)");
        }
    }
}
