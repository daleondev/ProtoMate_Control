"""Use the simulated plant clock to bound motion in both local and OPC UA workflows."""

import re
import time

import pytest


class SimulationDeadline:
    def __init__(self, status, seconds, stall_timeout):
        self.previous = self.plant_time(status)
        self.end = self.previous + seconds
        self.stall_timeout = stall_timeout
        self.last_progress = time.monotonic()
        self.next_sample = self.last_progress + 1

    @staticmethod
    def plant_time(status):
        match = re.search(r"time=([\d.]+) s", status)
        assert match, status
        return float(match[1])

    def sample_due(self):
        return time.monotonic() >= self.next_sample

    def expired(self, status):
        current = self.plant_time(status)
        now = time.monotonic()
        assert current >= self.previous, "Simulator clock went backwards"
        if current > self.previous:
            self.last_progress = now
        assert now - self.last_progress < self.stall_timeout, f"Simulator clock stalled at {current} s"
        self.previous = current
        self.next_sample = now + 1
        return current >= self.end


@pytest.fixture
def simulation_deadline():
    return SimulationDeadline
