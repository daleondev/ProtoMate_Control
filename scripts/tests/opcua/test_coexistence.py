"""Stage-1 tests against the real application, not the standalone sample."""

import asyncio
import time

import pytest
from asyncua import ua

from scripts.opcua.sdk_client import Client


def test_read_subscribe_and_reconnect_with_gui_and_icc(application):
    async def scenario():
        for _ in range(3):
            async with Client("opc.tcp://127.0.0.1:4840") as client:
                ns = await client.get_namespace_index("urn:protomate:control:v1")
                node = client.get_node(ua.NodeId("ProtoMate/System/Simulation", ns))
                assert await node.read_value() is True
                value = await node.read_data_value()
                assert value.SourceTimestamp is None or value.SourceTimestamp.year == 1601
                assert (
                    await client.get_node(ua.NodeId("ProtoMate/System/RemotePermission", ns)).read_value()
                    is False
                )
                names = {
                    str((await child.read_browse_name()).Name)
                    for child in await client.get_node(ua.NodeId("ProtoMate", ns)).get_children()
                }
                assert {"System", "Axes", "Robot", "Motors", "Capabilities"} <= names
                units = await client.get_node(
                    ua.NodeId("ProtoMate/Axes/Axis3/CommandedPosition/EngineeringUnits", ns)
                ).read_value()
                assert units.DisplayName.Text == "mm"
                with pytest.raises(ua.UaStatusCodeError):
                    await node.write_value(ua.DataValue(ua.Variant(False, ua.VariantType.Boolean)))

                class Handler:
                    def __init__(self):
                        self.values = []

                    def datachange_notification(self, _, value, data):
                        self.values.append(value)

                handler = Handler()
                subscription = await client.create_subscription(100, handler)
                await subscription.subscribe_data_change(node)
                deadline = asyncio.get_running_loop().time() + 3
                while not handler.values:
                    assert asyncio.get_running_loop().time() < deadline
                    await asyncio.sleep(0.05)
                assert handler.values == [True]
                await subscription.delete()

    asyncio.run(scenario())
    process, log = application
    process.stdin.write(b"state\ndisplay status\nopcua status\n")
    process.stdin.flush()
    time.sleep(0.5)
    text = log.read_text()
    assert "ICC: Connected (None)" in text
    assert "GUI running" in text and "errors=0" in text
    assert "failures=0" in text


def test_shared_diagnostics_are_read_only_and_async(application):
    async def scenario():
        async with Client("opc.tcp://127.0.0.1:4840") as client:
            ns = await client.get_namespace_index("urn:protomate:control:v1")

            def node(path):
                return client.get_node(ua.NodeId("ProtoMate/" + path, ns))

            await client.load_data_type_definitions()
            assert not await node("System/RemotePermission").read_value()
            for io in (False, True):
                for stacks in (False, True):
                    accepted = await node("Diagnostics").call_method(
                        node("Diagnostics/RefreshMemory"), io, stacks
                    )
                    assert accepted
                    deadline = time.monotonic() + 5
                    while True:
                        page = (
                            await node("Diagnostics").call_method(
                                node("Diagnostics/ReadStacks"), ua.Variant(0, ua.VariantType.UInt32)
                            )
                            if stacks
                            else await node("Diagnostics").call_method(node("Diagnostics/ReadHeap"))
                        )
                        if not page.busy:
                            assert page.available and page.io == io and not page.shared, page
                            if stacks:
                                assert page.records and all(row.capacity > 0 for row in page.records)
                            else:
                                assert page.reserved > 0
                                assert page.used > 0
                            break
                        assert time.monotonic() < deadline
                        await asyncio.sleep(0.05)
            graphics = await node("Diagnostics").call_method(node("Diagnostics/ReadGraphics"))
            assert graphics.available and graphics.frames > 0
            assert graphics.dma_errors == 0 and graphics.underruns == 0
            reports = await node("Diagnostics").call_method(node("Diagnostics/ReadReportStatus"))
            assert reports.available and not reports.saving and reports.level.name == "Error"
            configuration = await node("Settings").call_method(node("Settings/ReadConfiguration"))
            assert configuration.available and configuration.simulation and configuration.kinematics
            assert configuration.neutral_available and [
                configuration.neutral.axis1,
                configuration.neutral.axis2,
                configuration.neutral.axis3,
            ] == pytest.approx([0, -60, 15])
            assert configuration.motor_for_axis == [1, 2, 3]
            assert all(length > 0 for length in configuration.links_mm)
            assert configuration.motor_step_degrees == pytest.approx([0.1125, 0.1125, 0.225])
            for motor in ("M1", "M2", "M3"):
                defaults = await node("Motors/" + motor).call_method(
                    node("Motors/" + motor + "/ReadDefaults")
                )
                assert defaults.available and defaults.acceleration >= 0 and defaults.jerk >= 0
            messages = await node("Messages").call_method(
                node("Messages/ReadPage"), ua.Variant(0, ua.VariantType.UInt32)
            )
            assert len(messages.records) <= 8
            assert not await node("System/RemotePermission").read_value()

    asyncio.run(scenario())


def test_typed_methods_permission_and_duplicate_requests(application):
    process, _log = application

    async def scenario():
        async with Client("opc.tcp://127.0.0.1:4840") as client:
            ns = await client.get_namespace_index("urn:protomate:control:v1")

            def node(path):
                return client.get_node(ua.NodeId("ProtoMate/" + path, ns))

            system = node("System")
            with pytest.raises(ua.UaStatusCodeError):
                await system.call_method(node("System/BeginControl"))
            await client.load_data_type_definitions()

            async def wait_permission(expected):
                deadline = asyncio.get_running_loop().time() + 3
                while await node("System/RemotePermission").read_value() != expected:
                    assert asyncio.get_running_loop().time() < deadline, expected
                    await asyncio.sleep(0.05)

            process.stdin.write(b"opcua remote on\n")
            process.stdin.flush()
            await wait_permission(True)
            generation = await system.call_method(node("System/BeginControl"))

            def u64(value):
                return ua.Variant(value, ua.VariantType.UInt64)

            stopped = asyncio.Event()

            async def heartbeat():
                while not stopped.is_set():
                    assert await system.call_method(
                        node("System/Heartbeat"), u64(generation), ua.Variant([0] * 8, ua.VariantType.UInt64)
                    )
                    await asyncio.sleep(0.1)

            renew = asyncio.create_task(heartbeat())
            try:
                receipt = await system.call_method(node("System/Initialize"), u64(generation), u64(1))
                assert receipt.submitted, receipt
                duplicate = await system.call_method(node("System/Initialize"), u64(generation), u64(1))
                assert duplicate.operation == receipt.operation
                with pytest.raises(ua.UaStatusCodeError):
                    await system.call_method(node("System/Enable"), u64(generation), u64(1))
                deadline = asyncio.get_running_loop().time() + 5
                while True:
                    result = await system.call_method(node("System/GetOperation"), u64(receipt.operation))
                    if result.phase != 0:
                        assert result.phase == 1, result
                        break
                    assert asyncio.get_running_loop().time() < deadline
                    await asyncio.sleep(0.05)
                page = await node("Jobs").call_method(
                    node("Jobs/ReadPage"), ua.Variant(0, ua.VariantType.UInt32)
                )
                assert len(page.records) <= 8
                assert not await node("System/Enabled").read_value(), "Initialization must not enable"
                receipt = await node("Settings").call_method(
                    node("Settings/SetBrightness"),
                    u64(generation),
                    u64(2),
                    ua.Variant(23, ua.VariantType.UInt32),
                )
                assert receipt.submitted
                deadline = time.monotonic() + 3
                while await node("Settings/Brightness").read_value() != 23:
                    assert time.monotonic() < deadline
                    await asyncio.sleep(0.05)
                with pytest.raises(ua.UaStatusCodeError) as invalid:
                    await node("Settings").call_method(
                        node("Settings/SetBrightness"),
                        u64(generation),
                        u64(3),
                        ua.Variant(101, ua.VariantType.UInt32),
                    )
                assert invalid.value.code == ua.StatusCodes.BadOutOfRange
                messages = await node("Messages").call_method(
                    node("Messages/ReadPage"), ua.Variant(0, ua.VariantType.UInt32)
                )
                latest = max(row.sequence for row in messages.records)
                acknowledgement = await node("Messages").call_method(
                    node("Messages/Acknowledge"), u64(generation), u64(4), u64(latest)
                )
                assert acknowledgement.submitted
                messages = await node("Messages").call_method(
                    node("Messages/ReadPage"), ua.Variant(0, ua.VariantType.UInt32)
                )
                assert all(row.acknowledged for row in messages.records if row.sequence <= latest)

                async def set_cutoff(request, level):
                    return await node("Diagnostics").call_method(
                        node("Diagnostics/SetReportLevel"),
                        u64(generation),
                        u64(request),
                        ua.Variant(level, ua.VariantType.Int32),
                    )

                levels = ua.get_type(ua.NodeId("Types/Enums/ReportLevel", ns))
                receipt = await set_cutoff(5, levels.Warn)
                assert receipt.submitted
                assert (await set_cutoff(5, levels.Warn)).operation == receipt.operation
                with pytest.raises(ua.UaStatusCodeError) as conflict:
                    await set_cutoff(5, levels.Critical)
                assert conflict.value.code == ua.StatusCodes.BadInvalidArgument
                deadline = time.monotonic() + 5
                while True:
                    result = await system.call_method(node("System/GetOperation"), u64(receipt.operation))
                    if result.phase != 0:
                        assert result.phase == 1, result
                        break
                    assert time.monotonic() < deadline
                    await asyncio.sleep(0.05)
                status = await node("Diagnostics").call_method(node("Diagnostics/ReadReportStatus"))
                assert (
                    status.available
                    and status.level == levels.Warn
                    and not status.saving
                    and not status.error
                )
                with pytest.raises(ua.UaStatusCodeError) as unknown_level:
                    await set_cutoff(6, 256)
                assert unknown_level.value.code == ua.StatusCodes.BadOutOfRange
            finally:
                stopped.set()
                await renew
                process.stdin.write(b"opcua remote off\n")
                process.stdin.flush()
            await wait_permission(False)
            with pytest.raises(ua.UaStatusCodeError) as denied:
                await system.call_method(node("System/Enable"), u64(generation), u64(2))
            assert denied.value.code == ua.StatusCodes.BadUserAccessDenied
            with pytest.raises(ua.UaStatusCodeError) as denied_cutoff:
                await set_cutoff(7, levels.Info)
            assert denied_cutoff.value.code == ua.StatusCodes.BadUserAccessDenied

    asyncio.run(scenario())


def test_server_restart_releases_arena_and_revokes_permission(application):
    import os
    import re

    process, log = application

    def command(text):
        process.stdin.write((text + '\n').encode())
        process.stdin.flush()

    def wait_status(predicate):
        with log.open('rb') as console:
            console.seek(0, os.SEEK_END)
            deadline = time.monotonic() + 15
            reply = bytearray()
            while time.monotonic() < deadline:
                command('opcua status')
                time.sleep(0.1)
                reply.extend(console.read())
                rows = re.findall(
                    rb'opcua running=(\d).*? used=(\d+) remote_permission=(\d).*?failures=(\d+)', reply
                )
                if rows and predicate(tuple(map(int, rows[-1]))):
                    return tuple(map(int, rows[-1]))
            pytest.fail('Server lifecycle timeout: ' + reply.decode(errors='replace'))

    # Earlier clients may still have deferred channel cleanup. Compare freshly
    # constructed servers to one another, not to that transient connected state.
    baseline = None
    for _ in range(3):
        command('opcua remote on')
        command('opcua stop')
        stopped = wait_status(lambda s: s[0] == 0)
        assert stopped[1] == 0, ('Arena leaked after shutdown', stopped)
        assert stopped[2] == 0
        command('opcua start')
        running = wait_status(lambda s: s[0] == 1)
        if baseline is None:
            baseline = running[1]
        else:
            assert running[1] == baseline
        assert running[2:] == (0, 0)


def test_full_server_capacity_in_default_arena(application, monkeypatch):
    from test_capacity import test_two_sessions_four_subscriptions_sixty_four_items

    monkeypatch.setenv('OPCUA_ENDPOINT', 'opc.tcp://127.0.0.1:4840')
    test_two_sessions_four_subscriptions_sixty_four_items()


def test_fragmented_transport_with_full_model(application, monkeypatch):
    from test_transport import (
        test_abandoned_handshakes_and_fragmented_hello,
        test_application_reads_through_fragmenting_proxy,
    )

    monkeypatch.setenv('OPCUA_ENDPOINT', 'opc.tcp://127.0.0.1:4840')
    test_abandoned_handshakes_and_fragmented_hello()
    test_application_reads_through_fragmenting_proxy()
