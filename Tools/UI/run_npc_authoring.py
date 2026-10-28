"""Isolated Editor Python commandlet entry point; does not open/save any level."""
from pathlib import Path
exec(compile((Path(__file__).parent / 'author_npc_views.py').read_text(encoding='utf-8-sig'),'author_npc_views.py','exec'))
for phase in ('buttons','rows','shell','quest','research','trade_item','extra_views','configure','finish_layouts','finish_trade_cards'):
    run(phase)
