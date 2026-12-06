"""Exercise the remote tuning editor against an isolated simulator with a commissioned demo profile."""

import asyncio
import copy
import re
import time

import pytest
from asyncua import ua

from scripts.opcua.sdk_client import Client


def test_read_edit_save_and_reject_stale_tuning(application):
    process, log = application

    def command(text):
        process.stdin.write((text + "\n").encode())
        process.stdin.flush()

    async def scenario():
        async with Client("opc.tcp://127.0.0.1:4840") as client:
            ns = await client.get_namespace_index("urn:protomate:control:v1")
            await client.load_data_type_definitions()

            def node(path):
                return client.get_node(ua.NodeId("ProtoMate/" + path, ns))

            def u64(value):
                return ua.Variant(value, ua.VariantType.UInt64)

            async def read_settings():
                return await node("Settings").call_method(node("Settings/ReadMotionSettings"))

            async def save(request, revision, tuning):
                return await node("Settings").call_method(
                    node("Settings/SaveMotionSettings"), u64(generation), u64(request), u64(revision), tuning
                )

            async def outcome(receipt):
                assert receipt.submitted and receipt.operation, receipt
                deadline = time.monotonic() + 5
                while True:
                    status = await node("System").call_method(
                        node("System/GetOperation"), u64(receipt.operation)
                    )
                    if status.phase != 0:
                        return status
                    assert time.monotonic() < deadline, status
                    await asyncio.sleep(0.05)

            current = await read_settings()
            assert current.available and current.revision and current.hardware
            assert current.profile and current.profile_revision and current.status
            assert 0 < current.tuning.feed <= current.maximum_feed
            assert await node("Diagnostics/OpcUaClients").read_value() == 1
            assert all(
                0 < latch < seek <= maximum
                for latch, seek, maximum in zip(
                    current.tuning.latch, current.tuning.seek, current.maximum_seek, strict=True
                )
            )
            assert len(current.tuning.rotary_return) == 2 and current.tuning.linear_return > 0
            assert 0 < current.tuning.rotary_steps[-1] <= current.maximum_rotary_step
            assert 0 < current.tuning.linear_steps[-1] <= current.maximum_linear_step

            draft = copy.deepcopy(current.tuning)
            draft.feed /= 2
            generation = 0
            with pytest.raises(ua.UaStatusCodeError) as denied:
                await save(1, current.revision, draft)
            assert denied.value.code == ua.StatusCodes.BadUserAccessDenied
            command("opcua remote on")
            try:
                deadline = time.monotonic() + 3
                while not await node("System/RemotePermission").read_value():
                    assert time.monotonic() < deadline
                    await asyncio.sleep(0.05)
                generation = await node("System").call_method(node("System/BeginControl"))

                async def heartbeat():
                    while True:
                        assert await node("System").call_method(
                            node("System/Heartbeat"),
                            u64(generation),
                            ua.Variant([0] * 8, ua.VariantType.UInt64),
                        )
                        await asyncio.sleep(0.1)

                renew = asyncio.create_task(heartbeat())
                try:
                    submitted = await save(1, current.revision, draft)
                    assert (await save(1, current.revision, draft)).operation == submitted.operation
                    with pytest.raises(ua.UaStatusCodeError) as conflict:
                        await save(1, current.revision, current.tuning)
                    assert conflict.value.code == ua.StatusCodes.BadInvalidArgument

                    assert (await outcome(submitted)).phase == 1
                    updated = await read_settings()
                    assert updated.status == "Saved tuning" and updated.revision == current.revision + 1
                    assert updated.tuning.feed == pytest.approx(draft.feed)
                    assert updated.tuning.seek == pytest.approx(current.tuning.seek)

                    stale = await outcome(await save(2, current.revision, current.tuning))
                    assert stale.phase == 2 and "changed" in stale.reason.lower(), stale
                    invalid = copy.deepcopy(updated.tuning)
                    invalid.latch[0] = invalid.seek[0]
                    rejected = await outcome(await save(3, updated.revision, invalid))
                    assert rejected.phase == 2 and "latch" in rejected.reason.lower(), rejected
                    malformed = copy.deepcopy(updated.tuning)
                    malformed.seek.pop()
                    with pytest.raises(ua.UaStatusCodeError) as wrong_length:
                        await save(4, updated.revision, malformed)
                    assert wrong_length.value.code == ua.StatusCodes.BadOutOfRange
                    assert (await read_settings()).revision == updated.revision
                finally:
                    renew.cancel()
                    with pytest.raises(asyncio.CancelledError):
                        await renew
            finally:
                command("opcua remote off")

            # Read the durable file through the same mounted flash path as the local console.
            with log.open() as console:
                console.seek(0, 2)
                command("cat /flash/motion.toml")
                deadline = time.monotonic() + 3
                output = ""
                while not (feed := re.search(r"feed_mm_s\s*=\s*([0-9.eE+\-]+)\s*\n", output)):
                    assert time.monotonic() < deadline, output
                    output += console.read()
                    await asyncio.sleep(0.05)
                assert float(feed[1]) == pytest.approx(updated.tuning.feed)

    asyncio.run(scenario())
