# Kinetic Core HLS Example

This is a small standalone HLS bring-up module for workload 1:

```text
Tpsi(k,b,g) = g2kin(k,g) * psi(k,b,g)
```

Run with Vitis HLS:

```powershell
vitis_hls -f run_hls.tcl
```

The project intentionally uses fixed maximum dimensions and runtime descriptor
sizes so C simulation can validate both active elements and padded elements.
The AXI memory interface uses separate real and imaginary arrays so the pipeline
can read both parts of a complex value in the same iteration.
