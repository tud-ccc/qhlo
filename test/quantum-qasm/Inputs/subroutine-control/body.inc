while (retry) {
    reset ancilla;
    U(0,0,0) ancilla;
    retry = measure ancilla;
}
