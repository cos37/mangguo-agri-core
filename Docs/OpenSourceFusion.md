# 寮€婧愬厜娴?+ 杞紡閲岀▼璁¤瀺鍚堣皟鐮斾笌鏀归€犳柟妗?
鏃ユ湡锛?026-12-31锛圓sia/Shanghai锛?
## 1. 缁撹鎽樿

璋冪爺 ArduPilot Rover/EKF3銆丳X4 EKF2 鍜?ROS `robot_localization` 鍚庯紝寰楀埌涓€涓緢鏄庣‘鐨勭粨璁猴細

> **寮€婧愭柟妗堜笉鏄€渙dom 鍙仛棰勬祴銆乫low 鍋氬敮涓€浣嶇疆瑙傛祴鈥濓紝鑰屾槸鎶?odom 鍜?flow 閮戒綔涓洪€熷害瑙傛祴閫佽繘甯﹂€熷害鐘舵€佺殑 EKF锛屽啀閰嶅悎鏍囧畾銆佽娴嬮棬闄愩€佹椂闂村榻愬拰鍋忕疆/灏哄害澶勭悊銆?*

鍙﹀鍙戠幇涓€涓緢鍙兘鐨勭‖浠舵牴鍥狅細

> **褰撳墠鍏夋祦绂诲湴楂樺害 6.164cm锛屼綆浜?PMW3901 鐨?80mm 鏈€浣庡伐浣滆窛绂汇€?* PX4 鏂囨。鏄庣‘鍐?PMW3901鈥渁dapted to work between **80 mm and infinity**鈥濓紱LC307 灞炰簬鍚岀被鍏夋祦妯″潡锛屽綋鍓嶅畨瑁呴珮搴﹀緢鍙兘瀵艰嚧鍏夋祦璺熻釜骞呭€煎亸灏?涓嶇ǔ瀹氾紝杩涜€屼娇 50cm 鏃?flow 绉垎鍋忓皬銆?
## 2. 寮€婧愬疄鐜版€庝箞鐢ㄤ袱璺暟鎹?
### 2.1 ArduPilot Rover锛氳疆寮忕紪鐮佸櫒鏄€滈€熷害婧愨€?
ArduPilot Rover 鐨?EKF3 閰嶇疆杞紡缂栫爜鍣ㄦ椂锛?
- `EK3_SRC1_VELXY = 7`锛圵heelEncoder锛夆€斺€旂紪鐮佸櫒浣滀负**姘村钩閫熷害**瑙傛祴婧愶紱
- `EK3_SRC1_POSXY = 0`锛圢one锛夆€斺€斾笉鎶婄紪鐮佸櫒褰撶粷瀵逛綅缃娴嬶紱
- 浣嶇疆鐢?EKF 鐨勯€熷害鐘舵€佺Н鍒嗗緱鍒般€?
涔熷氨鏄锛孉rduPilot 鎶婅疆寮忕紪鐮佸櫒褰撲綔**杞︿綋閫熷害娴嬮噺**锛屼笉鏄彧褰撻娴嬭緭鍏ャ€?
鍙傝€冿細[ArduPilot Rover 鈥?Wheel Encoders](https://ardupilot.org/rover/docs/wheel-encoder.html)

### 2.2 ArduPilot Rover锛氬厜娴佷篃鏄€滈€熷害婧愨€?
鍏夋祦閰嶇疆鍚岀悊锛?
- `EK3_SRC1_VELXY = 5`锛圤ptical Flow锛夆€斺€斿厜娴佷綔涓?*姘村钩閫熷害**瑙傛祴锛?- `EK3_SRC1_POSXY = 0`鈥斺€斿厜娴佷笉鐩存帴浣滀负缁濆浣嶇疆锛?- 闇€瑕?`FLOW_HGT_OVR`锛堢鍦伴珮搴︼級鍜?`FLOW_FXSCALER / FLOW_FYSCALER`锛圶/Y 灏哄害锛夛紱
- 鏀寔 `EK3_FLOW_DELAY` 鍋氬厜娴佹椂闂村欢杩熻ˉ鍋匡紱
- 鏍囧畾娴佺▼鏄庣‘瑕佹眰娴嬮噺 `OF.flowX` 涓?`OF.bodyX`/`IMU.GyrX` 鐨勫叧绯伙紝鍐嶇敤 `FLOW_FXSCALER/FYSCALER` 淇銆?
鍙傝€冿細[ArduPilot Rover 鈥?Optical Flow Sensor Testing and Setup](https://ardupilot.org/rover/docs/common-optical-flow-sensor-setup.html)

### 2.3 ArduPilot EKF3锛氱姸鎬併€侀棬闄愩€佸欢杩熶笌鍋忕疆

EKF3 鐨勬枃妗ｆ槑纭鏄庯細

- 鐘舵€佸寘鍚?*浣嶇疆銆侀€熷害銆佸Э鎬併€侀檧铻?鍔犻€熷害璁″亸缃?*绛夛紱
- 鎵€鏈変紶鎰熷櫒娴嬮噺閮界粡杩?**innovation锛堟柊鎭級** 璁＄畻锛屽苟鐢?`_I_GATE` 鍋氫竴鑷存€ч棬闄愶紱鍒涙柊杩囧ぇ鐨勬祴閲忎細琚嫆缁濓紱
- 浣跨敤**寤惰繜鏃堕棿绐?*鎶婁笉鍚屽欢杩熺殑浼犳劅鍣ㄦ暟鎹榻愬埌鍚屼竴鏃堕棿锛?- 瀵瑰厜娴佹湁鏈€澶ц閫熺巼闄愬埗锛岄伩鍏嶄紶杈撴崯鍧忔垨浼犳劅鍣ㄨ窡涓嶄笂鏃剁殑鏁版嵁琚帴鍙楋紱
- 鍏夋祦鏇存柊鍏ュ彛鏄?`SelectFlowFusion()`锛涜疆寮忕紪鐮佸櫒銆佸厜娴併€丟PS銆佹皵鍘嬬瓑閮藉湪缁熶竴瑙傛祴妗嗘灦閲屻€?
鍙傝€冿細[ArduPilot 鈥?Extended Kalman Filter Navigation Overview and Tuning](https://ardupilot.org/dev/docs/extended-kalman-filter.html)

### 2.4 PX4 EKF2锛氬厜娴佹槸閫熷害瑙傛祴锛屼笖蹇呴』鏈夐珮搴?
PX4 鏂囨。锛?
- Optical Flow 浣跨敤**鏈濅笅鐨勭浉鏈?+ 鏈濅笅鐨勮窛绂讳紶鎰熷櫒**鍋?*閫熷害浼拌**锛?- 鍏夋祦鏁版嵁鈥渇used with other velocity data sources鈥濓紝鍗冲湪 EKF 涓笌鍏朵粬閫熷害婧愯瀺鍚堬紱
- 灏哄害鐢?`SENS_FLOW_SCALE` 鏍囧畾锛堢函鏃嬭浆鏃?`integrated_xgyro` 涓?`integrated_x` 搴斾竴鑷达級锛?- 鏈夊畨瑁呬綅缃亸绉诲弬鏁?`EKF2_OF_POS_X/Y/Z`锛?- 鍏夋祦杈撳嚭鏂瑰悜锛氬墠杩?+Y銆佸悗閫€ -Y銆佸彸绉?-X銆佸乏绉?+X锛堜笌鎴戜滑鐨勬墜鎸佹爣瀹氫竴鑷达級锛?- `PMW3901` 宸ヤ綔璺濈涓?**80 mm ~ infinity**銆?
鍙傝€冿細
- [PX4 鈥?Optical Flow](https://docs.px4.io/main/en/sensor/optical_flow)
- [PX4 鈥?PMW3901-Based Flow Sensors](https://docs.px4.io/main/en/sensor/pmw3901)

### 2.5 ROS `robot_localization`锛氬浼犳劅鍣ㄧ粺涓€鐘舵€佷及璁?
`robot_localization` 鐨勮璁″師鍒欐槸锛氱敤**浠绘剰鏁伴噺鐨勪紶鎰熷櫒**鍋氶潪绾挎€х姸鎬佷及璁★紝姣忎釜浼犳劅鍣ㄦ寜閰嶇疆璐＄尞 pose/twist 瑙傛祴锛岃€屼笉鏄寚瀹氭煇涓€涓紶鎰熷櫒姘歌繙鍙仛棰勬祴銆?
鍙傝€冿細[ROS Wiki 鈥?robot_localization](https://wiki.ros.org/robot_localization)

## 3. 鎴戜滑褰撳墠 EKF 涓庡紑婧愮殑宸窛

褰撳墠瀹炵幇锛?026-12-31 鏅氾級锛?
| 椤圭洰 | 褰撳墠瀹炵幇 | 寮€婧愬仛娉?|
|---|---|---|
| 鐘舵€?| 3 鐘舵€?`[x, y, yaw]`锛屾棤閫熷害鐘舵€?| 鍚€熷害鐘舵€侊紙PX4/ArduPilot EKF3 閮芥湁锛?|
| odom | 浠呬綔涓洪娴嬪閲?`mecanum_pos_ekf_predict()` | 浣滀负閫熷害瑙傛祴锛坄EK3_SRC1_VELXY=7`锛?|
| flow | 缁濆浣嶇疆瑙傛祴锛沗x_meas = x_before + flow_delta` | 閫熷害瑙傛祴锛坄EK3_SRC1_VELXY=5`锛?|
| 瑙傛祴闂ㄩ檺 | 鏃?| innovation gate锛坄_I_GATE`锛?|
| 鏃堕棿瀵归綈 | 姣?20ms 鍙栨渶鏂颁竴甯э紱鏃犲欢杩熻ˉ鍋?| 寤惰繜鏃堕棿绐?/ `EK3_FLOW_DELAY` |
| 灏哄害 | 涓€涓浐瀹?`BOARD_FLOW_SCALE` | 鏍囧畾 `FLOW_FXSCALER/FYSCALER` / `SENS_FLOW_SCALE` |
| 鍋忕疆 | 鏃?| EKF 浼拌闄€铻?鍔犻€熷害璁?纾佸姏璁＄瓑鍋忕疆 |
| 娴佸抚澶勭悊 | 鍙彇鏈€鏂?flow 甯э紝鍙兘涓腑闂村抚 | 鎸夋椂闂寸紦鍐叉祴閲忥紝寤惰繜瀵归綈 |

瀵瑰簲浠ｇ爜浣嶇疆锛?
- 棰勬祴鍙敤 odom锛歚BSP/Src/Board_Localization.c:316`
- flow 鍙彇鏈€鏂板抚锛歚Board_Localization.c:324-325`
- flow 浣滀负缁濆浣嶇疆瑙傛祴锛歚Board_Localization.c:350`
- 3 鐘舵€佸畾涔夛細`Model/KF/inc/mecanum_pos_ekf.h:21-28`
- 浣嶇疆鍣０/鍏夋祦鏉冮噸锛歚Model/KF/src/mecanum_pos_ekf.c:26-29`锛坄q_pos=1e-3`銆乣r_flow_pos=1e-4`锛?- 褰撳墠 `BOARD_FLOW_FUSION=0`锛歚BSP/Inc/Board_Config.h:122`

鍥犳褰撳墠鈥渙dom + flow鈥濅笉鏄袱涓嫭绔嬭娴嬬殑铻嶅悎锛?
1. odom 鍙繘鍏ラ娴嬶紝涓嶅弬涓庝綅缃?閫熷害淇锛?2. flow 鏄敮涓€浣嶇疆瑙傛祴锛屼笖鏉冮噸寰堥珮锛圧=1e-4锛夛紱
3. flow 鍋忓皬鏃讹紝EKF 琚?flow 鎷夊皬锛宱dom 娌℃湁鐙珛瑙傛祴鍘荤籂姝ｏ紱
4. 鍙彇鏈€鏂?flow 甯э紝EKF 蹇?鏅氫竴鎷嶆椂涓棿甯т細涓㈠け锛岄暱璺濈绱鍋忓皬锛?5. 娌℃湁闂ㄩ檺/灏哄害/楂樺害鑷€傚簲锛宖low 寮傚父鏃朵細琚洿鎺ユ帴鍙椼€?
## 4. 鏀归€犳柟妗?
### Phase 0锛氬厛纭楂樺害锛堟渶楂樹紭鍏堢骇锛?
褰撳墠 `BOARD_FLOW_HEIGHT_M=0.06164`锛屼綆浜?PMW3901 鐨?80mm 鏈€浣庡伐浣滆窛绂汇€傚缓璁細

1. 涓存椂鎶婂厜娴佹ā鍧楁姮楂樺埌 **10cm 宸﹀彸**锛?2. 鎵嬫寔/杞︿笉鍔紝鍒嗗埆鍋氫竴娆″墠杩?30cm 鍜屽彸绉?19cm 鐨?`flow test`锛?3. 瀵规瘮 6.16cm 涓?10cm 鐨?`sum_x/sum_y`锛?   - 鑻?10cm 鏃跺厜娴佸箙鍊兼槑鏄炬洿澶с€佸墠杩?妯Щ鏇翠竴鑷达紝璇存槑楂樺害纭疄鏄富鍥狅紱
   - 鍚庣画鎶婂畨瑁呴珮搴︽敼鍒?鈮?0cm锛屽苟閲嶆柊鏍囧畾 `BOARD_FLOW_SCALE`锛?4. 楂樺害鍥哄畾鍚庯紝鍐嶅仛涓€娆?50cm 瀵规瘮銆?
> 娉ㄦ剰锛氭姮楂樺悗鍏夋祦瑙掗€熷害浼氬彉灏忥紙瑙掗€熷害涓庨珮搴︽垚鍙嶆瘮锛夛紝浣嗕俊鍣瘮鍜岃窡韪ǔ瀹氭€у簲鏇村ソ锛泂cale 闇€閲嶆柊鏍囧畾銆?
### Phase 1锛? 鐘舵€侀€熷害 EKF锛堝榻愬紑婧愮粨鏋勶級

鐘舵€侊細

```text
[x, y, yaw, vx, vy]   // vx/vy 涓鸿溅浣撳墠鍚?宸﹀悜閫熷害
```

棰勬祴锛坓yro omega 浣滀负宸茬煡杈撳叆锛夛細

```text
x   += (vx*cos(yaw) - vy*sin(yaw)) * dt
y   += (vx*sin(yaw) + vy*cos(yaw)) * dt
yaw += omega * dt
vx,vy += 杩囩▼鍣０锛堥殢鏈烘父璧帮級
```

瑙傛祴锛?
1. **odom 閫熷害瑙傛祴** `[vx_odom, vy_odom]`锛屼粎褰撴湰鎷?odom 鏈夋晥鏃朵娇鐢紱
2. **flow 閫熷害瑙傛祴** `[vx_flow, vy_flow]`锛屼粎褰?flow valid銆佸勾榫勫悎鏍兼椂浣跨敤锛?3. **gyro yaw 瑙傛祴**锛岀户缁敤浜庤埅鍚戯紱
4. 涓や釜閫熷害瑙傛祴鍒嗗埆璁剧疆 `R_odom`銆乣R_flow`锛屽苟鍔犲叆 innovation gate锛?5. position 鐢遍€熷害绉垎锛屼笉鍐嶈鍗曚竴浼犳劅鍣ㄥ喅瀹氫綅缃€?
杩欐牱锛?
- odom 濂姐€乫low 宸?鈫?EKF 涓昏璺?odom锛?- 杞瓙鎵撴粦銆乫low 濂?鈫?flow 鍙互淇锛?- 涓よ矾閮芥湁鍋忓樊 鈫?闂ㄩ檺/灏哄害/鑷€傚簲 R 闄嶄綆鍧忚娴嬬殑褰卞搷锛?- 杩欐墠鏄€?+1>2鈥濈殑鍓嶆彁銆?
### Phase 2锛歠low 涓嶄涪甯?+ 鏃堕棿瀵归綈

- Board_Flow 澧炲姞鈥滆嚜涓婃璇诲彇浠ユ潵鐨?raw 绱姞鈥濇垨鐭幆褰㈢紦鍐诧紱
- EKF 姣忔媿娑堣垂鎵€鏈夋柊 flow 甯э紝鑰屼笉鏄彧鍙栨渶鏂颁竴甯э紱
- 浣跨敤 flow `timespan_us` 鍜?EKF `dt` 瀵归綈锛?- 蹇呰鏃跺弬鑰?`EK3_FLOW_DELAY` 鍋氬浐瀹氬欢杩熻ˉ鍋裤€?
### Phase 3锛氶棬闄愩€佸昂搴﹀拰鏉冮噸

- 鍏堟寜鍥哄畾楂樺害/鍥哄畾瀹夎瑙掓爣瀹?`BOARD_FLOW_SCALE`锛?- flow innovation 瓒呰繃 3蟽 鈫?鎷掔粷璇ュ抚锛堟垨澧炲ぇ R锛夛紱
- 闀挎椂闂村悓鍙?innovation 鈫?璁や负 flow 鏈夌郴缁熷亸缃紝闄嶆潈/鏍囪锛?- odom 缂鸿疆/鐢垫祦寮傚父/鎵撴粦鏃跺澶?`R_odom`锛?- 鐢ㄤ富鏈轰豢鐪熸敞鍏?flow 灏哄害鍋忓樊銆佷涪甯с€乷dom 鎵撴粦锛岄獙璇佽瀺鍚堜笉宸簬鍗曠嫭 odom銆?
## 5. 涓嬩竴姝?
1. 璇风敤鎴锋妸鍏夋祦妯″潡涓存椂鎶珮鍒?**10cm**锛屽仛涓€娆″墠杩?妯Щ鎵嬫寔鏍囧畾锛岀‘璁ら珮搴﹀奖鍝嶏紱
2. 鍚屾缂栧啓 5 鐘舵€侀€熷害 EKF 鐨勪富鏈轰豢鐪燂紙瀵规瘮 odom-only / flow-only / fused锛夛紱
3. 浠跨湡閫氳繃鍚庡啀鏀瑰浐浠躲€佷繚鎸?`BOARD_FLOW_FUSION=0` 鐩村埌瀹炶溅楠岃瘉锛?4. 30cm 鈫?50cm 鈫?1.5m 閫愮骇楠岃瘉銆?
褰撳墠杞﹀仠銆丒KF 鍋溿€乧ontrol IDLE銆丆AN TEC0锛屾湭鍙戜换浣曡繍鍔ㄥ懡浠ゃ€?
## 6. 涓绘満浠跨湡缁撴灉锛? 鐘舵€侀€熷害 EKF锛?
宸叉妸鏃?6 鐘舵€?EKF锛坄Model/KF/src/mecanum_ekf.c`锛夋墿灞曚负鏀寔**鍏夋祦閫熷害瑙傛祴**锛?
- `mecanum_ekf_update_flow()`锛氬杞︿綋 `vx/vy` 鍋氳娴嬶紝甯?3蟽 innovation gate锛?- `r_flow_v=0.10虏`銆乣flow_gate=3.0`锛?- 浠跨湡 `v=0.30m/s`銆?00 姝ワ紙10s锛夈€?0 娆″钩鍧囷紝娉ㄥ叆涓嶅悓鐨?odom/flow 鍋忓樊銆?
缁撴灉锛堟渶缁?x 璇樊锛岃礋鍊?鍋忓皬锛夛細

| 鍦烘櫙 | odom-only | flow-only | fused | flow 鎷掔粷鏁?|
|---|---:|---:|---:|---:|
| 涓よ矾閮藉ソ | -4.0mm | -0.6mm | -3.1mm | 0 |
| flow 鍋忓皬 20% | -4.0mm | -600.3mm | -123.1mm | 0 |
| odom 鍋忓皬 20%锛堟墦婊戯級 | -603.8mm | -0.6mm | -483.0mm | 0 |
| flow 鍋忓皬 50% | -4.0mm | -1499.9mm | -302.9mm | 0 |

瑙ｈ锛?
1. **涓よ矾閮藉ソ鏃?*锛宖used 姣?odom-only 濂斤紙-3.1 vs -4.0mm锛夛紝閫熷害铻嶅悎缁撴瀯鏈夋晥锛?2. **flow 鏈?20% 绯荤粺鍋忓皬鏃?*锛?蟽 gate 涓嶄細鎷掔粷锛?0% 涓嶆槸鈥滈噹鍊尖€濓級锛宖used 浠嶄細琚媺灏?123mm/3m锛?*flow 灏哄害蹇呴』鍏堟爣瀹?*锛?3. **odom 鎵撴粦 20%銆乫low 濂芥椂**锛宖used 姣?odom-only 濂斤紝浣嗗綋鍓?`r_wheel_v=0.05虏` 鏉冮噸浠嶅亸澶э紝鎻愬崌鏈夐檺锛涢渶瑕佽嚜閫傚簲 R/鎵撴粦妫€娴嬶紱
4. **flow 鍋忓皬 50%** 鏃?fused 鏄庢樉鍙樺樊锛岃鏄庡潖 flow 蹇呴』闄嶆潈/闅旂锛?5. 灏忚溅鍙湁 HWT101 鍗曡酱闄€铻猴紝**娌℃湁鍔犻€熷害璁?*锛汚rduPilot/PX4 鑳界敤 IMU 鍔犻€熷害棰勬祴閫熷害銆佽瘑鍒疆瀛愭墦婊?flow 寮傚父锛屾垜浠洰鍓嶇己灏戣繖涓嫭绔嬪弬鑰冦€傚洜姝ゆ洿渚濊禆锛?*姝ｇ‘鐨勫畨瑁呴珮搴︺€佹爣瀹氬ソ鐨?flow scale銆佸悎鐞嗙殑 R 鍜岄棬闄?*銆?
缁撹锛?*6 鐘舵€侀€熷害 EKF 鍊煎緱鍋氾紝浣嗕笉鑳芥浛浠?height/scale 鏍囧畾**銆傚厛瑙ｅ喅 6.164cm 浣庝簬 PMW3901 80mm 涓嬮檺鐨勯棶棰橈紝鍐嶈皥 1+1>2銆?
