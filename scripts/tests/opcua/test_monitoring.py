"""Read-only application monitoring contract, Linux and motor-disconnected GIGA."""

import asyncio
import os
import time

import pytest
from asyncua import ua

from scripts.opcua.sdk_client import Client


@pytest.mark.skipif(not os.environ.get("OPCUA_ENDPOINT"), reason="Set OPCUA_ENDPOINT to an integrated server")
def test_reflected_monitoring_and_cached_diagnostic_pages():
    async def scenario():
        async with Client(os.environ["OPCUA_ENDPOINT"], timeout=10) as client:
            ns = await client.get_namespace_index("urn:protomate:control:v1")

            def node(path):
                return client.get_node(ua.NodeId("ProtoMate/" + path, ns))

            failures = await node("Diagnostics/OpcUaAllocationFailures").read_value()
            await client.load_data_type_definitions()
            for io in (False, True):
                for stacks in (False, True):
                    assert await node("Diagnostics").call_method(
                        node("Diagnostics/RefreshMemory"), io, stacks
                    )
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
                            assert page.available and page.io == io, page
                            break
                        assert time.monotonic() < deadline
                        await asyncio.sleep(0.05)
                    if stacks:
                        rows = list(page.records)
                        for offset in range(6, page.total, 6):
                            more = await node("Diagnostics").call_method(
                                node("Diagnostics/ReadStacks"), ua.Variant(offset, ua.VariantType.UInt32)
                            )
                            assert more.available and not more.busy and more.io == io
                            rows.extend(more.records)
                        assert all(row.capacity > 0 and row.peak <= row.capacity for row in rows)
                        print(f"{'IO' if io else 'UI'} stacks: {rows}")
                    else:
                        print(f"{'IO' if io else 'UI'} heap: {page}")
                        assert page.reserved > 0 and page.used <= page.reserved
            messages = await node("Messages").call_method(
                node("Messages/ReadPage"), ua.Variant(0, ua.VariantType.UInt32)
            )
            assert len(messages.records) <= 8
            graphics = await node("Diagnostics").call_method(node("Diagnostics/ReadGraphics"))
            assert graphics.available and graphics.frames > 0, graphics
            assert graphics.underruns == 0 and graphics.dma_errors == 0 and graphics.render_failures == 0, (
                graphics
            )
            assert await node("Diagnostics/OpcUaAllocationFailures").read_value() == failures
            print(graphics)

    asyncio.run(scenario())
