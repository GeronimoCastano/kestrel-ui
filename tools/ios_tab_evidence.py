"""Check both the UIKit tab bar and the engine's response to its delegate."""
import json
import sys
from pathlib import Path


def selected_tab(path: Path, expected: str) -> bool:
    nodes = json.loads(path.read_text())
    buttons = [node for node in nodes if 'TabButton' in node.get('traits', [])]
    return (sorted(node.get('AXLabel', '') for node in buttons) == ['Home', 'Profile', 'Saved', 'Search']
            and [node.get('AXLabel') for node in buttons if 'Selected' in node['traits']] == [expected]
            and any(node.get('AXLabel') == f'{expected} selected' and 'StaticText' in node.get('traits', [])
                    for node in nodes))


if __name__ == '__main__':
    if not selected_tab(Path(sys.argv[1]), sys.argv[2]):
        sys.exit(f'UIKit and app must both select {sys.argv[2]}')
