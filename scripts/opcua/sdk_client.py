"""asyncua client for the bounded ProtoMate endpoint.

asyncua 2.1.0 discovers all Structure subtypes in one Read request. Complete
field definitions exceed our 16 KiB response limit in that batch. Read these
attributes individually; discovery and codecs remain the SDK implementation.
No command is retried or replayed by this adapter.
"""

from asyncua import Client as AsyncUaClient
from asyncua import ua


class Client(AsyncUaClient):
    async def read_attributes(self, nodeids, attr):
        batch = 1 if attr == ua.AttributeIds.DataTypeDefinition else 32
        result = []
        for start in range(0, len(nodeids), batch):
            result.extend(await super().read_attributes(nodeids[start : start + batch], attr))
        return result
