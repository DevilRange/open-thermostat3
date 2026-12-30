import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;

// Args: start end  -> print instruction listing (addr: bytes  mnemonic) over [start,end).
public class Listing extends GhidraScript {
    public void run() throws Exception {
        String[] a = getScriptArgs();
        Address cur = currentProgram.getAddressFactory().getAddress(a[0]);
        Address end = currentProgram.getAddressFactory().getAddress(a[1]);
        while (cur.compareTo(end) < 0) {
            Instruction in = getInstructionAt(cur);
            if (in == null) { cur = cur.add(1); continue; }
            byte[] b = in.getBytes();
            StringBuilder hx = new StringBuilder();
            for (byte x : b) hx.append(String.format("%02x ", x & 0xff));
            println(String.format("%s: %-14s %s", cur, hx.toString().trim(), in.toString()));
            cur = cur.add(in.getLength());
        }
    }
}
