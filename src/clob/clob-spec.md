# CLOB Spec Outline:

## Design Philosophy:
The CLOB should be a pure, passive data structure that only exposes functions that can be used to interact with or "peek" into the order book. 

The order book class should be a template that can be used to create many order book objects, each for a specific ticker.  

To reduce keep the implementation logic clean, we trust that any order added is a valid order. It's unrealistic, but will suffice for a preliminary implementation.

## Features
- Store orders based on price-time-priority 
- Return the best bid and ask price
- Return any price level's depth
- Cancel any order by the order's ID
- Add new orders
- Consume orders

