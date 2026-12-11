// Export functions, sizes, call edges and bad-disassembly flags as TSV.
// @category CaesarIV
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.symbol.*;
import java.io.*;
public class ExportFuncs extends GhidraScript {
  public void run() throws Exception {
    String out = getScriptArgs()[0];
    Listing L = currentProgram.getListing();
    try (PrintWriter f = new PrintWriter(new FileWriter(out))) {
      f.println("entry\tname\tsize\tranges\tninsn\tthunk\tnoreturn\tcallconv\tcallers\tcallees");
      for (Function fn : L.getFunctions(true)) {
        AddressSetView b = fn.getBody(); long n = 0;
        InstructionIterator it = L.getInstructions(b, true);
        while (it.hasNext()) { it.next(); n++; }
        StringBuilder r = new StringBuilder();
        for (AddressRange ar : b) { if (r.length() > 0) r.append(','); r.append(ar.getMinAddress()).append('-').append(ar.getMaxAddress()); }
        f.println(fn.getEntryPoint() + "\t" + fn.getName(true) + "\t" + b.getNumAddresses() + "\t" + r + "\t" + n + "\t" + fn.isThunk() + "\t" + fn.hasNoReturn() + "\t" + fn.getCallingConventionName() + "\t" + fn.getCallingFunctions(monitor).size() + "\t" + fn.getCalledFunctions(monitor).size());
      }
    }
    println("exported " + L.getFunctions(true).hasNext());
  }
}
