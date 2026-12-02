from pathlib import Path


import xspcomm as xsp
from xspcomm import *
import sys
from asyncio import run, create_task, sleep

def test_xdata():
    a: XData = XData(32, XData.In)
    b: XData = XData(32, XData.In)
    c: XData = XData(129, XData.In)
    e: XData = XData(0, XData.In)
    f: XData = XData(4, XData.In)
    x = c.SubDataRef(1, 32)
    y = c.SubDataRef(5, 32)
    y.value = -1
    assert not hasattr(xsp, "XPin")
    assert not hasattr(a, "xdata")
    print("x:", x.value, "y:", y.value)
    print("a == b", a == b)
    a.value = 1
    print("a == b", a == b)
    try:
        print("a == 2:", 2 == a)
        raise Exception("AssertionError not raised")
    except AssertionError as _:
        print("test == assertion pass")

    # test ImmSet export and write-mode restore
    assert hasattr(XData, "ImmSet")
    imm = XData(32, XData.InOut)
    imm.AsFallWrite()
    imm.ImmSet(0x1234)
    assert imm.value == 0x1234
    assert imm.GetWriteMode() == XData.Fall

    imm_bytes = XData(64, XData.InOut)
    imm_bytes.AsRiseWrite()
    imm_bytes.ImmSet(b"\x78\x56\x34\x12")
    assert imm_bytes.value == 0x12345678
    assert imm_bytes.GetWriteMode() == XData.Rise

    imm_wide = XData(129, XData.InOut)
    imm_wide.AsRiseWrite()
    imm_wide.ImmSet(-1)
    assert imm_wide.S() == -1
    assert imm_wide.GetWriteMode() == XData.Rise

    # test SubDataRef
    body = XData(200, XData.InOut)
    shadow_clones = [body.SubDataRef(i * 6, 6) for i in range(33)]
    for i in range(len(shadow_clones)):
        s = shadow_clones[i]
        s.value = 0b101011
        assert body.value == (0b101011 << (i * 6))
        s.value = 0

    data = XData(64, XData.InOut)
    data.value = -1
    data[0] = 0
    print("org: %64s" % data.AsBinaryString())
    data.value = 0
    ref2 = data.SubDataRef(30, 6)
    ref2.value = -1
    print("af2: %64s" % data.AsBinaryString())
    data.value = -1
    print("org: %64s" % data.AsBinaryString())
    ref2.value = 0
    print("af2: %64s" % data.AsBinaryString())

    TEST_DPI_LR(DPI_TEST_VR)
    TEST_DPI_LW(0)
    TEST_DPI_VR(DPI_TEST_VR)
    TEST_DPI_VW(DPI_TEST_VR)
    print("------------")
    a.SetWriteMode(a.Imme)
    e.SetWriteMode(e.Imme)
    a.BindDPIRW(DPI_TEST_VR, DPI_TEST_VW)
    a.value = 1
    e.value = 0

    l_value = 0xffffffffffffffffff123456
    print("size: ", l_value.bit_length(), "a:", a.value, "e: ", e.value)

    c.value = l_value

    b.value = a
    a.value = "0x123123123123123123123"
    b.value = 0xffffffff
    b[0] = 0
    print(a, b, b[0])
    print("long c: ", hex(c.value))

    port = XPort("x_")
    port.Add("a", a)
    port.Add("b", a)
    print(port)
    print(port["a"])
    port.SetZero()
    print(port["a"])
    c.value = -2
    f.value = -1
    assert c.S() == -2
    assert f.S() == -1

    port["a"] = 1
    print(f"expected 1, actual {port['a'].value}")
    port["a"].value = 2
    print(f"expected 2, actual {port['a'].value}")
    print("prefix:", port.GetPrefix())
    print(" raw pins:", port.GetKeys(True))
    print("     pins:", port.GetKeys())
    
    clk = XClock(lambda a: 1 if print("lambda stp: ", a) else 0)
    clk.StepRis(lambda c, x, y: print("lambda ris: ", c, x, y), (1, 2))
    clk.StepRis(lambda c, x, y: print("lambda fal: ", c, x, y), (3, 4))

    echo = XEcho(a.CSelf(), b.CSelf())
    print("echo:", a.value, b.value)
    a.value = 1
    b.value = b'A'
    clk.StepRis(echo.GetCb(), echo.CSelf())
    clk.Step(1)
    a.value = 0
    b.value = b'B'
    clk.Step(1)
    a.value = 1
    b.value = b'C'
    clk.Step(1)
    print(clk)
    clk.RawStep(1)
    print(clk)

    # test clock
    port1 = XPort("x_")
    port1.Add("a", a)
    port1.Add("b", b)
    port2 = port1.SelectPins(["a", "b"])
    print(port2.String())
    
    # test xclock u64 step/cbs
    clk = XClock(TEST_get_u64_step_func(), 0x123)
    clk.StepRis(TEST_get_u64_ris_fal_cblback_func(), 0x456)
    clk.StepFal(TEST_get_u64_ris_fal_cblback_func(), 0x987)
    clk.Step(3)

    # test xsignal_cfg.h
    cfg = XSignalCFG(str(Path(__file__).resolve().parents[2] / "fixtures/signal_cfg.yaml"))
    cfg2 = XSignalCFG(str(Path(__file__).resolve().parents[2] / "fixtures/signal_cfg_map.yaml"))
    assert cfg.String() == cfg2.String(), "%s != %s" % (cfg.String().strip(), cfg2.String().strip())

    # test cstring
    cs1 = CString("cs1")
    cs2 = CString("------------")
    cs1.Set(cs2.Get())
    assert cs1.Get() == cs2.Get()


async def test_async():
    clk = XClock(lambda a: 0)
    clk.StepRis(lambda c : print("lambda ris: ", c))
    task = create_task(clk.RunStep(30))
    print("test      AStep:", clk.clk)
    await clk.AStep(3)
    print("test ACondition:", clk.clk)
    await clk.ACondition(lambda: clk.clk == 20)
    print("test        cpm:", clk.clk)
    await task

async def test_async_event():
    print("test_async_event")
    clk = XClock(lambda a: 0)
    clk.StepRis(lambda c : print("lambda ris: ", c))
    task = create_task(clk.RunStep(30))

    async def awaited_func(event, event2):
        await event.wait()
        print("event has been waited")
        event2.set()
        print("event2 has been set")

    async def set_event(event, event2):
        await clk.AStep(2)
        event.set()
        print("event has been set")
        await event2.wait()
        print("event2 has been waited")


    # Wrong usage: use asyncio.Event
    # set and wait will not occur in the same cycle
    import asyncio
    events = [asyncio.Event() for _ in range(2)]
    create_task(awaited_func(events[0], events[1]))
    create_task(set_event(events[0], events[1]))

    await clk.AStep(5)


    # Right usage: use Event in xspcomm
    # All set and wait will occur in the same cycle
    events = [Event() for _ in range(2)]
    create_task(awaited_func(events[0], events[1]))
    create_task(set_event(events[0], events[1]))


    await task


def test_change_callback_contract():
    # The change callback carries a 64-bit value. A narrower director signature
    # silently drops the high bits, so this pins the Python-facing contract.
    from xspcomm.pyxspcomm import cb_void_bool_XDatap_u43_voidp

    class _Recorder(cb_void_bool_XDatap_u43_voidp):
        def __init__(self):
            super().__init__()
            self.set_force_callable()
            self.values = []

        def call(self, _valid, _signal, value, _args):
            self.values.append(value)

    recorder = _Recorder()
    wide_change = XData(64, XData.InOut)
    wide_change.OnChange(recorder)
    wide_change.value = 0x123456789ABCDEF0
    assert recorder.values and recorder.values[-1] == 0x123456789ABCDEF0, recorder.values

    # Above 64 bits the documented behaviour is the low 64 bits; wider reads
    # must go through the XData argument inside the callback.
    wide_recorder = _Recorder()
    wider = XData(128, XData.InOut)
    wider.OnChange(wide_recorder)
    wider.Set(int("0xfedcba98765432100123456789abcdef", 16))
    assert wide_recorder.values and wide_recorder.values[-1] == 0x0123456789ABCDEF, wide_recorder.values


def test_kmp_sequence_binding():
    assert hasattr(xsp, "XSequenceStepKind_KmpNext")
    step = XSequenceStep()
    step.minimum = 3
    assert step.minimum == 3

    signal = XData(8, XData.InOut)
    clock = XClock(lambda dump: 0)
    engine = XTriggerEngine(clock)
    engine.AcquireClock()
    handle = None
    try:
        def eq(value):
            return engine.ExprNewCompare(
                ExprOp_EQ, engine.ExprNewSignal(signal), engine.ExprNewConst(value))

        def step_desc(kind, root, minimum=0):
            item = XSequenceStep()
            item.kind = kind
            item.root = root
            item.minimum = minimum
            return item

        point = XCoveragePoint()
        point.signal = signal
        program = XTriggerProgram()
        program.kind = XTriggerProgramKind_Sequence
        program.overlap = False
        program.steps = XSequenceStepVector([
            step_desc(XSequenceStepKind_Wait, eq(1)),
            step_desc(XSequenceStepKind_KmpNext, eq(2), 0),
            step_desc(XSequenceStepKind_KmpNext, eq(1), 0),
            step_desc(XSequenceStepKind_KmpNext, eq(2), 1),
            step_desc(XSequenceStepKind_KmpNext, eq(3), 2),
        ])
        bin_desc = XCoverageBin()
        bin_desc.point_id = 0
        bin_desc.program = program
        handle = engine.ArmEdge(XPhase_RisingStable)
        assert handle.IsValid()
        engine.AttachCoverage(handle, XCoveragePointVector([point]),
                              XCoverageBinVector([bin_desc]), -1, -1, True, 1024,
                              False, 1, True)
        for sample in (1, 2, 1, 2, 1, 2, 3):
            signal.value = sample
            assert len(engine.RunUntil(2).hits) == 0
        snapshot = engine.CoverageSnapshot(handle)
        assert snapshot.counters[-1] == 1
        assert snapshot.diagnostics[7] == 1
        assert snapshot.diagnostics[8] == 1
        assert snapshot.diagnostics[9] == 0
        assert snapshot.diagnostics[13] == 1
    finally:
        if handle is not None and handle.IsValid():
            engine.Disarm(handle)
        engine.ReleaseClock()


if __name__ == "__main__":
    test_xdata()
    test_kmp_sequence_binding()
    test_change_callback_contract()
    run(test_async())
    run(test_async_event())
    print("version: %s" % version())
