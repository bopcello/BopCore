import pandapower as pp
net = pp.create_empty_network()
a = pp.create_bus(net, vn_kv=20); b = pp.create_bus(net, vn_kv=20)
pp.create_ext_grid(net, a)
pp.create_line(net, a, b, length_km=5, std_type="NA2XS2Y 1x240 RM/25 12/20 kV")
pp.create_load(net, b, p_mw=2, q_mvar=0.5)
pp.runpp(net)
print(net.res_bus)
