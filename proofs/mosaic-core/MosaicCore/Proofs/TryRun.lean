import MosaicCore.Proofs.StmtAll
import MosaicCore.Proofs.FragCompat
import MosaicCore.Proofs.FuncExit
import MosaicCore.Proofs.DeferClean

namespace MosaicCore

def Stmt.tryOK (sigs : List Sig) : Stmt → Bool
  | .tryEnum _ _ body => body.tryOK sigs
  | .deferIn cleanup body => cleanup.cleanupOK && body.tryOK sigs
  | .errDeferIn cleanup body => cleanup.cleanupOK && body.tryOK sigs
  | .seq first second => first.tryOK sigs && second.tryOK sigs
  | .letIn _ init body => init.noBorrow && body.tryOK sigs
  | s => s.noBorrow

def TryArgBorrowFree (sigs : List Sig) (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧ (∀ p ∈ f.locals, p.2.noBorrow = true) ∧
    f.body.tryOK sigs = true ∧ f.result.noBorrow = true

def RunSpecT (sigs : List Sig) (σ σ' : AState) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task),
    Inv σ c 0 → (c.result.map Val.refs).getD [] = [] → c.result = none →
    DefersInv σ c.defers →
    (∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧ Inv σ' c' 0 ∧
        c'.env = c.env ∧ c'.result = none ∧ c'.defers = c.defers ∧
        DefersInv σ' c'.defers)
    ∨
    (∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) c' ∧ Inv [] c' 0 ∧
        c'.env = [] ∧ c'.defers = [] ∧ c'.ks = [] ∧
        ∃ v t, c'.result = some v ∧ Owns c'.mem t v 0)

theorem Inv.withParts {σ : AState} {c c' : Config} {fl : Cnt} (h : Inv σ c fl)
    (hm : c'.mem = c.mem) (hn : c'.next = c.next) (he : c'.env = c.env) : Inv σ c' fl := by
  obtain ⟨e, hE, hN, hA⟩ := h
  refine ⟨e, ?_, hN, ?_⟩
  · rw [hm, he]
    exact hE
  · refine ⟨hA.le, fun a => ?_, fun a ha => ?_⟩
    · rw [hm]
      exact hA.iff a
    · rw [hm]
      exact hA.fresh a (by rw [← hn]; exact ha)

theorem Inv.withKs {σ : AState} {c : Config} {fl : Cnt} (h : Inv σ c fl) (ks : List Task) :
    Inv σ (c.withKs ks) fl := by
  obtain ⟨e, hE, hN, hA⟩ := h
  exact ⟨e, hE, hN, Acct.withKs hA ks⟩

theorem exitAll_linearMoved :
    ∀ (σ : AState), NodupKeys σ → allLinearMoved σ = true →
      exitAll σ [] (σ.map Prod.fst) = .ok []
  | [], _, _ => rfl
  | (x, i) :: rest, hN, hA => by
    unfold allLinearMoved at hA
    simp only [List.all_cons, Bool.and_eq_true] at hA
    obtain ⟨hi, hrest⟩ := hA
    unfold NodupKeys at hN
    simp only [List.map_cons, List.nodup_cons] at hN
    obtain ⟨hxnot, hNrest⟩ := hN
    have hNfull : NodupKeys ((x, i) :: rest) := by
      unfold NodupKeys
      simp only [List.map_cons, List.nodup_cons]
      exact ⟨hxnot, hNrest⟩
    have hcond : (!(i.init == Init.avail || i.init == Init.maybe) || !i.ty.hasLinear) = true := by
      by_cases hl : i.ty.hasLinear = true
      · have hne : (i.init != Init.avail && i.init != Init.maybe) = true := by
          simpa [hl] using hi
        simp only [Bool.and_eq_true, bne_iff_ne] at hne
        have h1 : (i.init == Init.avail) = false := beq_false_of_ne hne.1
        have h2 : (i.init == Init.maybe) = false := beq_false_of_ne hne.2
        simp [h1, h2, hl]
      · have hl' : i.ty.hasLinear = false := by simpa using hl
        simp [hl']
    have hcondProp : (¬ i.init = Init.avail ∧ ¬ i.init = Init.maybe) ∨
        i.ty.hasLinear = false := by
      by_cases hl : i.ty.hasLinear = true
      · have hne : (i.init != Init.avail && i.init != Init.maybe) = true := by
          simpa [hl] using hi
        simp only [Bool.and_eq_true, bne_iff_ne] at hne
        exact Or.inl hne
      · exact Or.inr (by simpa using hl)
    have hlk : List.lookup x ((x, i) :: rest) = some i := by simp [List.lookup]
    have hconf1 : loansConflict ((x, i) :: rest) [] [] Mode.exclusive
        [⟨Root.frame x, []⟩] none = false := by
      simp [loansConflict]
    have hexit : exitVar ((x, i) :: rest) [] [] x = .ok rest := by
      simp [exitVar, hlk, hcondProp, hconf1, require, bind, Except.bind, pure, Except.pure, filter_head hNfull]
    unfold exitAll
    simp only [List.map_cons, Except.bind_eq_ok']
    refine ⟨rest, hexit, ?_⟩
    exact exitAll_linearMoved rest hNrest hrest

theorem stmt_keys_try (sigs : List Sig) :
    ∀ (s : Stmt) (σ : AState) (live : List Var) (σ' : AState),
      checkStmt sigs σ live s = .ok σ' → s.tryOK sigs = true →
      σ'.map Prod.fst = σ.map Prod.fst
  | .tryEnum x okVar body, σ, live, σ', h, hb => by
    simp only [Stmt.tryOK] at hb
    obtain ⟨i, okTy, errTy, σb, hxi, hity, hinit, hcopy, hokNone, hAll, hcb, hex⟩ :=
      tryEnum_inv h
    have hk := stmt_keys_try sigs body _ live σb hcb hb
    have hokFresh : okVar ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hokNone)
    have hk'' : σb.map Prod.fst = okVar :: σ.map Prod.fst := by
      rw [hk]
      simp only [List.map_cons]
      rw [update_keys]
    obtain ⟨info, hl, hlin, hσ'⟩ := exitVar_inv hex
    have hfilter : σ'.map Prod.fst = (σb.map Prod.fst).filter (· != okVar) := by
      rw [hσ']
      exact filter_keys σb okVar
    rw [hfilter, hk'']
    simp only [List.filter_cons]
    have hself : (okVar != okVar) = false := by simp
    simp only [hself, Bool.false_eq_true, ite_false]
    apply List.filter_eq_self.mpr
    intro z hz
    have hz' : z ≠ okVar := fun e => hokFresh (e ▸ hz)
    simp [hz']
  | .seq a b, σ, live, σ', h, hb => by
    obtain ⟨σ1, h1, h2⟩ := seq_inv h
    simp only [Stmt.tryOK, Bool.and_eq_true] at hb
    rw [stmt_keys_try sigs b σ1 live σ' h2 hb.2, stmt_keys_try sigs a σ _ σ1 h1 hb.1]
  | .letIn x init body, σ, live, σ', h, hb => by
    obtain ⟨hnoneX, t, ht, σ1, hbc, hexit⟩ := letIn_inv h
    have hb' : init.noBorrow = true ∧ body.tryOK sigs = true := by
      simpa [Stmt.tryOK, Bool.and_eq_true] using hb
    have hinitKeys := expr_keys sigs init σ _ [] t ht
      (Expr.fragOK_of_noBorrow sigs init hb'.1)
    have hk := stmt_keys_try sigs body _ live σ1 hbc hb'.2
    simp only [List.map_cons] at hk
    rw [hinitKeys] at hk
    obtain ⟨info, hl, hlin, hσ'⟩ := exitVar_inv hexit
    have hxFresh : x ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hnoneX)
    have hfilter : σ'.map Prod.fst = (σ1.map Prod.fst).filter (· != x) := by
      rw [hσ']
      exact filter_keys σ1 x
    rw [hfilter, hk]
    simp only [List.filter_cons]
    have hself : (x != x) = false := by simp
    simp only [hself, Bool.false_eq_true, ite_false]
    apply List.filter_eq_self.mpr
    intro z hz
    have hz' : z ≠ x := fun e => hxFresh (e ▸ hz)
    simp [hz']
  | .skip, σ, live, σ', h, hb =>
    stmt_keys sigs .skip σ live σ' h (Stmt.fragOK_of_noBorrow sigs .skip hb)
  | .assign target value, σ, live, σ', h, hb =>
    stmt_keys sigs (.assign target value) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.assign target value) hb)
  | .cond test t e, σ, live, σ', h, hb =>
    stmt_keys sigs (.cond test t e) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.cond test t e) hb)
  | .matchEnum x y lt z rt, σ, live, σ', h, hb =>
    stmt_keys sigs (.matchEnum x y lt z rt) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.matchEnum x y lt z rt) hb)
  | .whileLoop _ _, _, _, _, _, hb => by simp [Stmt.tryOK, Stmt.noBorrow] at hb
  | .deferIn cleanup body, σ, live, σ', h, hb => by
    obtain ⟨σ1, σ2, _, h1, _, h2, hσ2⟩ := deferIn_inv h
    rw [hσ2, of_decide_eq_true h2, of_decide_eq_true h1]
  | .errDeferIn cleanup body, σ, live, σ', h, hb => by
    obtain ⟨σ1, σ2, _, h1, _, h2, hσ2⟩ := errDeferIn_inv h
    rw [hσ2, of_decide_eq_true h2, of_decide_eq_true h1]
  | .repeatN n body, σ, live, σ', h, hb =>
    stmt_keys sigs (.repeatN n body) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.repeatN n body) hb)
  | .consume target, σ, live, σ', h, hb =>
    stmt_keys sigs (.consume target) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.consume target) hb)
  | .ret value, σ, live, σ', h, hb =>
    stmt_keys sigs (.ret value) σ live σ' h
      (Stmt.fragOK_of_noBorrow sigs (.ret value) hb)

theorem run_plain_t (sigs : List Sig) (s : Stmt) (σ : AState) (live : List Var) (σ' : AState)
    (h : checkStmt sigs σ live s = .ok σ') (hb : s.noBorrow = true) :
    RunSpecT sigs σ σ' s := by
  intro c rest hI hres hnone hDef
  obtain ⟨c', hr, hI', he, hres', hde, _⟩ :=
    run_stmt sigs s σ live σ' h (Stmt.fragOK_of_noBorrow sigs s hb) c rest 0 hI hres
  refine Or.inl ⟨c', hr, hI', he, by rw [hres', hnone], hde, ?_⟩
  rw [hde]
  exact hDef.transfer (checkStmt_types sigs s σ live σ' h)

theorem run_try_enum (sigs : List Sig)
    (σ σ' : AState) (live : List Var) (x okVar : Var) (body : Stmt)
    (i : VarInfo) (okTy errTy : Ty) (σb : AState)
    (hxi : σ.lookup x = some i) (hity : i.ty = Ty.enum okTy errTy)
    (hinit : i.init = Init.avail) (hcopy : (okTy.isCopy && errTy.isCopy) = true)
    (hokNone : (σ.lookup okVar).isNone = true)
    (hAll : allLinearMoved (σ.update x fun j => { j with init := Init.moved, loans := [] }) = true)
    (hb : checkStmt sigs ((okVar, ⟨okTy, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) live body = .ok σb)
    (hex : exitVar σb live [] okVar = .ok σ')
    (hbody : RunSpecT sigs ((okVar, ⟨okTy, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) σb body) :
    RunSpecT sigs σ σ' (.tryEnum x okVar body) := by
  intro c rest hI hres hnone hdef
  have hI0 : Inv σ c 0 := hI
  obtain ⟨envC, hE, hN, hAcct⟩ := hI
  obtain ⟨a0, n, ctx, hel, hvX, henvC, hcl⟩ := hE.split hN hxi
  obtain ⟨w, hw, hown⟩ := hvX.avail hinit
  rw [hity] at hown
  have hcopy' : okTy.isCopy = true ∧ errTy.isCopy = true := by
    simpa [Bool.and_eq_true] using hcopy
  have hcopyEnum : (Ty.enum okTy errTy).isCopy = true := by
    simpa [Ty.isCopy] using hcopy
  have hn : n = 0 := Owns.copy_zero hown hcopyEnum
  have hR0 : NoRefs (c.withKs rest) := (Inv.noRefs hI0 hres).withKs rest
  have hacc : accessRef { c with ks := rest } [] [] Mode.exclusive (.var x) =
      some ⟨a0, []⟩ := by
    have hr : resolve { c with ks := rest } [] (.var x) = some (⟨a0, []⟩, false) := by
      simp [resolve, hel]
    exact accessRef_ok (c := { c with ks := rest }) hR0 (p := .var x) (r := ⟨a0, []⟩)
      (v := false) hr [] Mode.exclusive
  cases hown with
  | enumLeft _ _ pv _ hpayload =>
    let fl : Cnt := 0
    let m1 : Mem := (c.mem.set a0 (some Val.gone)).set c.next (some pv)
    let c1 : Config := { c with mem := m1, next := c.next + 1, env := (okVar, c.next) :: c.env }
    have hlt : a0 < c.next := by
      by_cases h : a0 < c.next
      · exact h
      · exfalso
        have hle : c.next ≤ a0 := Nat.le_of_not_lt h
        have hnmem : c.mem a0 = none := hAcct.fresh a0 hle
        rw [hw] at hnmem
        simp at hnmem
    have hne_lt : a0 ≠ c.next := Nat.ne_of_lt hlt
    have hctx_a0 : ctx a0 = 0 := by
      have h1 := hAcct.le a0
      rw [henvC] at h1
      simp [Cnt.add_apply, Cnt.one_apply, hn] at h1
      omega
    have hctx_next : ctx c.next = 0 := by
      have h1 := hAcct.free_next
      rw [henvC] at h1
      have hne : c.next ≠ a0 := fun e => hne_lt e.symm
      simp [Cnt.add_apply, Cnt.one_apply, hn, hne] at h1
      omega
    have hctxEq : ∀ b, 0 < ctx b → m1 b = c.mem b := by
      intro b hb
      have hb1 : b ≠ a0 := fun e => by rw [e, hctx_a0] at hb; omega
      have hb2 : b ≠ c.next := fun e => by rw [e, hctx_next] at hb; omega
      simp [m1, hb1, hb2]
    have hm1a : m1 a0 = some Val.gone := by simp [m1, hne_lt]
    have hvXM : VarOK m1 { i with init := Init.moved, loans := [] } a0 0 :=
      ⟨Val.gone, hm1a, by simp⟩
    have hσx' : σ.update x (fun j => { j with init := Init.moved, loans := [] }) =
        σ.update x (fun _ => { i with init := Init.moved, loans := [] }) :=
      AState.update_const σ x i _ hN hxi
    have hExm : EnvOK m1 (σ.update x fun j => { j with init := Init.moved, loans := [] })
        c.env (ctx + Cnt.one a0 + 0) := by
      rw [hσx']
      exact hcl m1 { i with init := Init.moved, loans := [] } 0 hctxEq hvXM
    have hm1next : m1 c.next = some pv := by simp [m1]
    have hpayload0 : Owns c.mem okTy pv 0 := by
      rw [← hn]
      exact hpayload
    have hownP0 : Owns m1 okTy pv 0 :=
      Owns.frame hpayload0 (fun b hb => by simp at hb)
    have hvB : VarOK m1 ⟨okTy, Init.avail, []⟩ c.next 0 :=
      ⟨pv, hm1next, hownP0⟩
    let envC1 : Cnt := Cnt.one c.next + 0 + (ctx + Cnt.one a0 + 0)
    have hE1 : EnvOK m1 ((okVar, ⟨okTy, Init.avail, []⟩) ::
        σ.update x fun j => { j with init := Init.moved, loans := [] })
        ((okVar, c.next) :: c.env) envC1 :=
      EnvOK.cons okVar ⟨okTy, Init.avail, []⟩ c.next 0 (ctx + Cnt.one a0 + 0) envC1 _
        c.env hvB hExm rfl
    have hkeysx : (σ.update x fun j => { j with init := Init.moved, loans := [] }).map Prod.fst =
        σ.map Prod.fst := update_keys σ x _
    have hN1 : NodupKeys ((okVar, ⟨okTy, Init.avail, []⟩) ::
        σ.update x fun j => { j with init := Init.moved, loans := [] }) := by
      unfold NodupKeys at hN ⊢
      simp only [List.map_cons, List.nodup_cons]
      constructor
      · rw [hkeysx]
        exact lookup_none_not_mem (by simpa using hokNone)
      · rw [hkeysx]
        exact hN
    let cA : Config := { c with mem := c.mem.set a0 (some Val.gone) }
    have hAcctA : Acct cA (envC + fl) := by
      apply hAcct.rewrite (c' := cA)
      · intro b
        by_cases hb : b = a0
        · subst hb
          simp [cA, Mem.set_apply, hw]
        · simp [cA, Mem.set_apply, hb]
      · rfl
    have hAcct1 : Acct c1 ((envC + fl) + Cnt.one c.next) := by
      exact Acct.alloc (c := cA) (c' := c1) (tot := envC + fl) (v := pv) hAcctA
        (by simp [cA, c1, m1]) (by simp [cA, c1])
    have hAcct1' : Acct c1 (envC1 + fl) := by
      apply Acct.congr hAcct1
      apply Cnt.ext
      intro b
      simp [envC1, Cnt.add_apply, Cnt.one_apply, henvC, hn]
      omega
    have hInv1 : Inv ((okVar, ⟨okTy, Init.avail, []⟩) ::
        σ.update x fun j => { j with init := Init.moved, loans := [] }) c1 fl :=
      ⟨envC1, hE1, hN1, hAcct1'⟩
    have hstep : step sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest)) =
        some (c1.withKs (Task.run body :: Task.exitScope c.next :: rest)) := by
      simp only [step, stepStmt, Config.withKs]
      rw [hacc]
      simp [Mem.read, Mem.write, hw, Val.getAt, Val.setAt, Val.whole, Owns.whole hpayload, ensure, c1, m1]
    have hArmTypes : ∀ y j, σ.lookup y = some j →
        ∃ k, ((okVar, (⟨okTy, Init.avail, []⟩ : VarInfo)) ::
          σ.update x fun j => { j with init := Init.moved, loans := [] }).lookup y = some k ∧
          k.ty = j.ty := by
      intro y j hy
      have hyok : y ≠ okVar := by
        intro e
        subst e
        exact lookup_none_not_mem (by simpa using hokNone) (key_of_lookup _ _ _ hy)
      rw [lookup_cons_ne okVar y _ _ hyok]
      rw [update_lookup, hy]
      by_cases hyx : y = x
      · subst hyx
        refine ⟨{ j with init := Init.moved, loans := [] }, by simp, rfl⟩
      · refine ⟨j, by simp [hyx], rfl⟩
    have hDefArm : DefersInv ((okVar, (⟨okTy, Init.avail, []⟩ : VarInfo)) ::
        σ.update x fun j => { j with init := Init.moved, loans := [] }) c1.defers := by
      have := hdef.transfer hArmTypes
      simpa [c1] using this
    have hres1c : (c1.result.map Val.refs).getD [] = [] := by simp [c1, hnone]
    have hnone1c : c1.result = none := by simp [c1, hnone]
    rcases hbody c1 (Task.exitScope c.next :: rest) (by simpa using hInv1)
        hres1c hnone1c hDefArm with
      ⟨c3, hr3, hI3, he3, hres3, hde3, hD3⟩ |
      ⟨cR, hrR, hIR, heR, hdeR, hksR, v, t, hresR, hownR⟩
    · have henv3 : c3.env = (okVar, c.next) :: c.env := by simpa [c1] using he3
      obtain ⟨info0, σ0, hArm⟩ := hI3.cons_shape henv3
      rw [hArm] at hI3
      obtain ⟨info, hlinfo, hlin, hσout⟩ := exitVar_inv hex
      rw [hArm] at hlinfo hσout
      simp only [List.lookup, beq_self_eq_true, Option.some.injEq] at hlinfo
      subst hlinfo
      have hN3 : NodupKeys ((okVar, info0) :: σ0) := hI3.choose_spec.2.1
      have hσ' : σ' = σ0 := by rw [hσout, filter_head hN3]
      obtain ⟨c4, hr4, hI4, he4, hres4, hde4, hfr4⟩ :=
        exit_scope sigs c3 rest okVar c.next info0 σ0 c.env 0 hI3 henv3
          (by simp [hres3]) hlin
      have hDfinal : DefersInv σ' c3.defers := by
        intro e he
        obtain ⟨hok, hty⟩ := hD3 e he
        refine ⟨hok, fun y hy => ?_⟩
        obtain ⟨i, hi, hity⟩ := hty y hy
        have hIn3 : e ∈ c3.defers := he
        rw [hde3] at hIn3
        have hIn : e ∈ c.defers := by simpa [c1] using hIn3
        obtain ⟨i0, hi0, _⟩ := (hdef e hIn).2 y hy
        have hyok : y ≠ okVar := by
          intro eq
          subst eq
          exact lookup_none_not_mem (by simpa using hokNone) (key_of_lookup _ _ _ hi0)
        obtain ⟨j, hj, hjt⟩ := exitVar_types hex y i hi hyok
        exact ⟨j, hj, hjt.trans hity⟩
      refine Or.inl ⟨c4, ?_, ?_, he4, by rw [hres4, hres3], ?_, ?_⟩
      · exact Reaches.step hstep (Reaches.trans hr3 hr4)
      · simpa [hσ'] using hI4
      · rw [hde4, hde3]
      · rw [hde4]
        exact hDfinal
    · refine Or.inr ⟨cR, Reaches.step hstep hrR, hIR, heR, hdeR, hksR, v, t, hresR, hownR⟩
  | enumRight _ _ pv _ hpayload =>
    have hlt : a0 < c.next := by
      by_cases h : a0 < c.next
      · exact h
      · exfalso
        have hle : c.next ≤ a0 := Nat.le_of_not_lt h
        have hnmem : c.mem a0 = none := hAcct.fresh a0 hle
        rw [hw] at hnmem
        simp at hnmem
    have hne_lt : a0 ≠ c.next := Nat.ne_of_lt hlt
    have hctx_a0 : ctx a0 = 0 := by
      have h1 := hAcct.le a0
      rw [henvC] at h1
      simp [Cnt.add_apply, Cnt.one_apply, hn] at h1
      omega
    have hctxEq : ∀ b, 0 < ctx b → c.mem.set a0 (some Val.gone) b = c.mem b := by
      intro b hb
      have hb1 : b ≠ a0 := fun e => by rw [e, hctx_a0] at hb; omega
      simp [hb1]
    have hmEa : c.mem.set a0 (some Val.gone) a0 = some Val.gone := by simp
    have hvXM : VarOK (c.mem.set a0 (some Val.gone))
        { i with init := Init.moved, loans := [] } a0 0 :=
      ⟨Val.gone, hmEa, by simp⟩
    have hσx' : σ.update x (fun j => { j with init := Init.moved, loans := [] }) =
        σ.update x (fun _ => { i with init := Init.moved, loans := [] }) :=
      AState.update_const σ x i _ hN hxi
    have hExm : EnvOK (c.mem.set a0 (some Val.gone))
        (σ.update x fun j => { j with init := Init.moved, loans := [] })
        c.env envC := by
      rw [hσx', henvC, hn]
      simpa using hcl (c.mem.set a0 (some Val.gone))
        { i with init := Init.moved, loans := [] } 0 hctxEq hvXM
    have hkeysx : (σ.update x fun j => { j with init := Init.moved, loans := [] }).map Prod.fst =
        σ.map Prod.fst := update_keys σ x _
    have hNx : NodupKeys (σ.update x fun j => { j with init := Init.moved, loans := [] }) := by
      unfold NodupKeys at hN ⊢
      rw [hkeysx]
      exact hN
    let pending := c.defers.map fun entry => Task.run entry.2
    let cE : Config := { c with
      mem := c.mem.set a0 (some Val.gone)
      defers := []
      result := some (Val.variant true pv)
      ks := pending ++ (c.env.map fun p => Task.exitScope p.2) }
    have hAcctE : Acct cE (envC + 0) := by
      apply hAcct.rewrite (c' := cE)
      · intro b
        by_cases hb : b = a0
        · subst hb; simp [cE, hw]
        · simp [cE, hb]
      · rfl
    have hInvE : Inv (σ.update x fun j => { j with init := Init.moved, loans := [] }) cE 0 :=
      ⟨envC, hExm, hNx, hAcctE⟩
    have hdefX : DefersInv (σ.update x fun j => { j with init := Init.moved, loans := [] }) c.defers := by
      apply hdef.transfer
      intro y j hy
      rw [update_lookup, hy]
      by_cases hyx : y = x
      · subst hyx
        exact ⟨{ j with init := Init.moved, loans := [] }, by simp, rfl⟩
      · exact ⟨j, by simp [hyx], rfl⟩
    have hstep : step sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest)) =
        some (cE.withKs (pending ++ (c.env.map fun p => Task.exitScope p.2))) := by
      simp only [step, stepStmt, Config.withKs]
      rw [hacc]
      simp [Mem.read, Mem.write, hw, Val.getAt, Val.setAt, Val.whole, ensure, cE, pending,
        Owns.whole hpayload]
    have hresE : (cE.result.map Val.refs).getD [] = [] := by
      simp [cE, Val.refs, Owns.refs hpayload]
    obtain ⟨S', cD, hfold, hrD, hID, heD, hresD, hdeD⟩ :=
      run_defers sigs c.defers
        (σ.update x fun j => { j with init := Init.moved, loans := [] }) cE
        (c.env.map fun p => Task.exitScope p.2) hdefX hInvE hresE
    obtain ⟨hNS', hAS'⟩ := cleanFold_inv c.defers
      (σ.update x fun j => { j with init := Init.moved, loans := [] }) hdefX hNx hAll
    have hNS : NodupKeys S' := by rw [hfold]; exact hNS'
    have hAS : allLinearMoved S' = true := by rw [hfold]; exact hAS'
    have hexitAll := exitAll_linearMoved S' hNS hAS
    have hresDnil : (cD.result.map Val.refs).getD [] = [] := by rw [hresD]; exact hresE
    obtain ⟨cz, hrz, hIz, hez, hresz, hdez, hfrz⟩ :=
      exits_run sigs [] c.env S' [] cD 0 hID (by simpa [cE] using heD) hresDnil hexitAll
    have hcDdef : cD.defers = [] := by
      rw [hdeD]
    refine Or.inr ⟨cz.withKs [], Reaches.step hstep (Reaches.trans hrD (by simpa using hrz)),
      Inv.withKs hIz [], by simpa [Config.withKs] using hez,
      by rw [show (cz.withKs []).defers = cz.defers from rfl, hdez, hcDdef], rfl,
      Val.variant true pv, Ty.enum okTy errTy, ?_, ?_⟩
    · rw [Config.withKs_result, hresz, hresD]
    · have hp0 : Owns c.mem errTy pv 0 := by
        rw [← hn]
        exact hpayload
      have hpFrame : Owns (cz.withKs []).mem errTy pv 0 :=
        Owns.frame hp0 (fun b hb => by simp at hb)
      exact Owns.enumRight okTy errTy pv 0 hpFrame

theorem run_seq_t (sigs : List Sig) (σ σ1 σ2 : AState) (a b : Stmt)
    (ha : RunSpecT sigs σ σ1 a) (hb : RunSpecT sigs σ1 σ2 b) :
    RunSpecT sigs σ σ2 (.seq a b) := by
  intro c rest hI hres hnone hdef
  have hseq : step sigs (c.withKs (Task.run (.seq a b) :: rest)) =
      some (c.withKs (Task.run a :: Task.run b :: rest)) := by
    simp [step, stepStmt, Config.withKs]
  rcases ha c (Task.run b :: rest) hI hres hnone hdef with
    ⟨c1, hr1, hI1, he1, hnone1, hdef1, hD1⟩ |
    ⟨cR, hr1, hI1, he1, hdefR, hksR, v, t, hvR, hownR⟩
  · rcases hb c1 rest hI1 (by rw [hnone1]; rfl) hnone1 hD1 with
      ⟨c2, hr2, hI2, he2, hnone2, hdef2, hD2⟩ |
      ⟨cR, hr2, hI2, he2, hdefR, hksR, v, t, hresR, hownR⟩
    · exact Or.inl ⟨c2, Reaches.step hseq (Reaches.trans hr1 hr2), hI2, by rw [he2, he1],
        hnone2, by rw [hdef2, hdef1], hD2⟩
    · exact Or.inr ⟨cR, Reaches.step hseq (Reaches.trans hr1 hr2), hI2, he2,
        hdefR, hksR, v, t, hresR, hownR⟩
  · exact Or.inr ⟨cR, Reaches.step hseq hr1, hI1, he1, hdefR, hksR, v, t, hvR, hownR⟩

theorem run_letIn_t (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var)
    (init : Expr) (body : Stmt) (hbInit : init.noBorrow = true)
    (hnoneX : (σ.lookup x).isNone = true) (t : Typed)
    (ht : checkExpr sigs σ (body.vars ++ live) [] init = .ok t)
    (σ1 : AState)
    (hbodyCheck : checkStmt sigs ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: t.state)
      live body = .ok σ1)
    (hexit : exitVar σ1 live [] x = .ok σ')
    (hbody : RunSpecT sigs ((x, ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩) :: t.state)
      σ1 body) :
    RunSpecT sigs σ σ' (.letIn x init body) := by
  intro c rest hI hres hnone hdef
  have hR := Inv.noRefs hI hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', _⟩ :=
    eval_okF sigs init σ (body.vars ++ live) [] t ht
      (Expr.fragOK_of_noBorrow sigs init hbInit)
      (c.withKs (Task.run body :: rest)) [] envC 0 hE hN
      (hA.withKs _ |>.congr (Cnt.ext fun y => by simp)) (hR.withKs _)
  have hN' := nodup_of_env hE hE' hN
  have hfree : (envC' + 0 + nv + nc) p.next = 0 := hA'.free_next
  simp only [Cnt.add_apply] at hfree
  let m1 := p.mem.set p.next (some p.value)
  let c1 : Config := (c.withMN m1 (p.next + 1)).withEnv ((x, p.next) :: c.env)
  let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
  have hm1 : ∀ b, b ≠ p.next → m1 b = p.mem b := fun b hb => by simp [m1, hb]
  have hEnew : EnvOK m1 ((x, entry) :: t.state) ((x, p.next) :: c.env)
      (Cnt.one p.next + nv + envC') := by
    refine EnvOK.cons x entry p.next nv envC' _ t.state c.env ⟨p.value, by simp [m1], ?_⟩ ?_ rfl
    · exact Owns.frame hown (fun b hb => hm1 b (fun e => by subst e; omega))
    · exact hE'.frame (fun b hb => hm1 b (fun e => by subst e; omega))
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hEnew hR.2
  have hAc : Acct c1 ((Cnt.one p.next + nv + envC') + 0 + nc) := by
    have := hA'.alloc (c' := c1) (v := p.value) rfl rfl
    exact this.congr (Cnt.ext fun y => by simp <;> omega)
  have hN1 : NodupKeys ((x, entry) :: t.state) := by
    have hk := lookup_none_not_mem (σ := σ) (by simpa using hnoneX)
    have hk' : x ∉ t.state.map Prod.fst := by
      have k1 : t.state.map Prod.fst = c.env.map Prod.fst := hE'.keys
      rw [k1, ← hE.keys]
      exact hk
    unfold NodupKeys at hN' ⊢
    simp only [List.map_cons, List.nodup_cons]
    exact ⟨hk', hN'⟩
  have hInitTypes := checkExpr_types sigs init σ (body.vars ++ live) [] t ht
  have hArmTypes : ∀ y j, σ.lookup y = some j →
      ∃ k, ((x, entry) :: t.state).lookup y = some k ∧ k.ty = j.ty := by
    intro y j hy
    have hyx : y ≠ x := by
      intro eq
      subst eq
      exact lookup_none_not_mem (by simpa using hnoneX) (key_of_lookup _ _ _ hy)
    obtain ⟨k, hk, hkt⟩ := hInitTypes y j hy
    refine ⟨k, ?_, hkt⟩
    rw [lookup_cons_ne x y _ _ hyx]
    exact hk
  have hDefArm : DefersInv ((x, entry) :: t.state) c.defers := hdef.transfer hArmTypes
  have hstep : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.run body ::
        Task.exitScope p.next :: rest)) := by
    have hdefStep : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
        (evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] init).bind fun p =>
          some (((c.withMN (p.mem.set p.next (some p.value)) (p.next + 1)).withEnv
            ((x, p.next) :: c.env)).withKs
              (p.consumed.map Task.consumeVal ++ Task.run body :: Task.exitScope p.next :: rest)) :=
      rfl
    rw [hdefStep, hev]
    rfl
  have hOL : OwnsList c1.mem p.consumed nc := OwnsList.frame hcons (fun b hb => hm1 b
    (fun e => by subst e; omega))
  have hc1 := consume_list_ok sigs p.consumed nc c1
    (Task.run body :: Task.exitScope p.next :: rest) hOL hR1
    (fun b => by have := hAc.le b; simp at this; omega)
  let c2 := c1.withMem (c1.mem.erase nc)
  have hE2 : EnvOK c2.mem ((x, entry) :: t.state) c2.env (Cnt.one p.next + nv + envC') :=
    hEnew.frame (fun b hb => by
      have := hAc.le b
      simp [c2, c1, Mem.erase_apply]
      simp at this hb
      omega)
  have hI2 : Inv ((x, entry) :: t.state) c2 0 :=
    ⟨Cnt.one p.next + nv + envC', hE2, hN1,
      (hAc.erase (c' := c2) (tot := (Cnt.one p.next + nv + envC') + 0) rfl rfl).congr
        (Cnt.ext fun y => by simp)⟩
  have hnone2 : c2.result = none := by simp [c2, c1, hnone]
  have hres2 : (c2.result.map Val.refs).getD [] = [] := by rw [hnone2]; rfl
  have hc2def : c2.defers = c.defers := rfl
  have hDefC2 : DefersInv ((x, entry) :: t.state) c2.defers := by
    rw [hc2def]
    exact hDefArm
  rcases hbody c2 (Task.exitScope p.next :: rest) hI2 hres2 hnone2 hDefC2 with
    ⟨c3, hr3, hI3, he3, hres3, hde3, hD3⟩ |
    ⟨cR, hrR, hIR, heR, hdeR, hksR, v, tt, hresR, hownR⟩
  · have henv3 : c3.env = (x, p.next) :: c.env := by simpa [c2, c1] using he3
    obtain ⟨i1, σ0, hArm⟩ := hI3.cons_shape henv3
    rw [hArm] at hI3
    obtain ⟨info, hl, hlin, hσ'⟩ := exitVar_inv hexit
    rw [hArm] at hl hσ'
    have hinfo : info = i1 := by simpa [List.lookup] using hl.symm
    subst info
    have hN3 : NodupKeys ((x, i1) :: σ0) := hI3.choose_spec.2.1
    have hσ'eq : σ' = σ0 := by rw [hσ', filter_head hN3]
    obtain ⟨c4, hr4, hI4, he4, hres4, hde4, _⟩ :=
      exit_scope sigs c3 rest x p.next i1 σ0 c.env 0 hI3 henv3
        (by rw [hres3]; rfl) hlin
    have hDfinal : DefersInv σ' c3.defers := by
      intro e he
      obtain ⟨hok, hty⟩ := hD3 e he
      refine ⟨hok, fun y hy => ?_⟩
      obtain ⟨i, hi, hity⟩ := hty y hy
      have hIn : e ∈ c.defers := by
        have h1 : e ∈ c3.defers := he
        rw [hde3, hc2def] at h1
        exact h1
      obtain ⟨i0, hi0, _⟩ := (hdef e hIn).2 y hy
      have hyx : y ≠ x := by
        intro eq
        subst eq
        exact lookup_none_not_mem (by simpa using hnoneX) (key_of_lookup _ _ _ hi0)
      obtain ⟨j, hj, hjt⟩ := exitVar_types hexit y i hi hyx
      exact ⟨j, hj, hjt.trans hity⟩
    refine Or.inl ⟨c4, ?_, ?_, he4, by rw [hres4, hres3], by rw [hde4, hde3, hc2def], ?_⟩
    · exact Reaches.step hstep (Reaches.trans hc1 (Reaches.trans hr3 hr4))
    · simpa [hσ'eq] using hI4
    · rw [hde4]
      exact hDfinal
  · refine Or.inr ⟨cR, Reaches.step hstep (Reaches.trans hc1 hrR), hIR, heR, hdeR,
      hksR, v, tt, hresR, hownR⟩


end MosaicCore
