// Export selected functions for evidence review; no executable patching.
// @category C3CisRE
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.mem.MemoryBlock;
import java.io.PrintWriter;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

public class ExportCisFunctions extends GhidraScript {
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2) throw new IllegalArgumentException("output path and function names required");
        Set<String> wanted = new HashSet<>(Arrays.asList(args).subList(1, args.length));
        // Model known peripheral ranges as volatile, never as ordinary RAM.
        for (String base : new String[]{"60031000", "600c1000"}) {
            if (currentProgram.getMemory().getBlock(toAddr(base)) == null) {
                MemoryBlock block = currentProgram.getMemory().createUninitializedBlock(
                    "RE_MMIO_" + base, toAddr(base), 0x1000, false);
                block.setRead(true);
                block.setWrite(true);
                block.setExecute(false);
                block.setVolatile(true);
            }
        }
        DecompInterface decompiler = new DecompInterface();
        try (PrintWriter out = new PrintWriter(args[0])) {
            if (!decompiler.openProgram(currentProgram)) throw new IllegalStateException("decompiler open failed");
            out.println("/* GHIDRA OUTPUT: inferred types/ABIs are NOT confirmed declarations. */");
            out.println("/* Program: " + currentProgram.getName() + ", language: " + currentProgram.getLanguageID() + " */");
            FunctionIterator functions = currentProgram.getFunctionManager().getFunctions(true);
            while (functions.hasNext() && !monitor.isCancelled()) {
                Function function = functions.next();
                if (!wanted.remove(function.getName())) continue;
                out.println("\n/* " + function.getName() + " @ " + function.getEntryPoint() + " */");
                DecompileResults result = decompiler.decompileFunction(function, 60, monitor);
                if (result.decompileCompleted() && result.getDecompiledFunction() != null)
                    out.println(result.getDecompiledFunction().getC());
                else out.println("/* FAILED: " + result.getErrorMessage() + " */");
            }
            for (String missing : wanted) out.println("/* NOT FOUND: " + missing + " */");
        } finally { decompiler.dispose(); }
    }
}
