import MosaicCore.Proofs.ScalarTryExit

namespace MosaicCore

theorem SInvE.moveEnum {σ : AState} {L : List Var} {c : Config} (h : SInvE σ L c) {x : Var}
    {i : VarInfo} {a : Addr} (hxi : σ.lookup x = some i) (hea : c.env.lookup x = some a)
    (hty : i.ty = Ty.enum Ty.int Ty.int) (hinit : i.init = Init.avail) :
    SInvE (σ.update x fun j => { j with init := Init.moved, loans := [] }) L
      (c.withMem (c.mem.set a (some Val.gone))) := by
  have hinj := h.injective
  have hba : ∀ {y b}, c.env.lookup y = some b → y = x → b = a := by
    intro y b hb hyx
    subst hyx
    rw [hea] at hb
    exact (Option.some.inj hb).symm
  have hneq : ∀ {y b}, y ≠ x → c.env.lookup y = some b → b ≠ a := by
    intro y b hyx hb hba'
    apply hyx
    apply hinj y x b hb
    rw [hba']
    exact hea
  have hvalsx := h.vals x i a hxi hea
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · rw [update_keys]
    exact h.keys
  · rw [update_keys]
    exact h.nodup
  · exact h.addrs
  · intro y j b hy hb
    rw [update_lookup] at hy
    obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hy
    by_cases hyx : y = x
    · subst hyx
      rw [hxi] at hj0
      cases hj0
      simp only [ite_true] at hjj
      subst hjj
      refine Or.inr ⟨rfl, ?_, ?_⟩
      · simp [hty]
      · have hbEq : b = a := hba hb rfl
        subst hbEq
        simp [Config.withMem]
    · simp only [hyx, ite_false] at hjj
      subst hjj
      have hne := hneq hyx hb
      rcases h.vals y j0 b hj0 hb with ⟨hav, hc⟩ | ⟨hmv, htye, hgone⟩
      · refine Or.inl ⟨hav, ?_⟩
        rcases hc with ⟨ht, k, hk⟩ | ⟨ht, tag, p, hk⟩ | ⟨m, r, ht, hk⟩
        · exact Or.inl ⟨ht, k, by simpa [Config.withMem, hne] using hk⟩
        · exact Or.inr (Or.inl ⟨ht, tag, p, by simpa [Config.withMem, hne] using hk⟩)
        · exact Or.inr (Or.inr ⟨m, r, ht, by simpa [Config.withMem, hne] using hk⟩)
      · refine Or.inr ⟨hmv, htye, ?_⟩
        simpa [Config.withMem, hne] using hgone
  · intro y hy b w hlk hw
    by_cases hba' : b = a
    · subst hba'
      have hyx : y = x := by
        apply hinj y x b hlk
        exact hea
      subst hyx
      have hwGone : w = Val.gone := by
        have h' : Val.gone = w := by simpa [Config.withMem, Mem.set] using hw
        exact h'.symm
      subst hwGone
      intro hh hhm
      simp [Val.refs] at hhm
    · have hw' : c.mem b = some w := by simpa [Config.withMem, hba'] using hw
      have hyx : y ≠ x := fun e => hba' (hba hlk e)
      have hc := h.cover y hy b w hlk hw'
      rw [show AState.loansOf (σ.update x fun j => { j with init := Init.moved, loans := [] }) y
          = σ.loansOf y by simp [AState.loansOf, update_lookup, hyx]]
      apply hc.transport (fun z bb hz => by simpa [Config.withMem] using hz)
      intro z j hz hjt
      rw [update_lookup, hz]
      have hzx : z ≠ x := by
        intro e
        subst e
        rw [hxi] at hz
        cases hz
        rw [hty] at hjt
        cases hjt
      exact ⟨j, by simp [hzx], hjt⟩
  · intro b
    by_cases hba' : b = a
    · subst hba'
      have hv : ∃ v, c.mem b = some v := by
        rcases hvalsx with ⟨_, hc⟩ | ⟨_, _, hg⟩
        · rcases hc with ⟨_, k, hk⟩ | ⟨_, tag, p, hk⟩ | ⟨m, r, _, hk⟩
          · exact ⟨Val.int k, hk⟩
          · exact ⟨Val.variant tag (Val.int p), hk⟩
          · exact ⟨m.handle r, hk⟩
        · exact ⟨Val.gone, hg⟩
      obtain ⟨v, hv⟩ := hv
      have hm : b ∈ c.env.map Prod.snd :=
        List.mem_map.mpr ⟨(x, b), lookup_mem_pairs _ _ _ hea, rfl⟩
      simp [Config.withMem, Mem.set, hm, hv]
    · simpa [Config.withMem, hba'] using h.cells b
  · intro b hb
    have hlt : a < c.next := by
      rcases Nat.lt_or_ge a c.next with h | hle
      · exact h
      · exfalso
        have hnone := h.fresh a hle
        rcases hvalsx with ⟨_, hc⟩ | ⟨_, _, hg⟩
        · rcases hc with ⟨_, k, hk⟩ | ⟨_, tag, p, hk⟩ | ⟨m, r, _, hk⟩
          · rw [hnone] at hk; simp at hk
          · rw [hnone] at hk; simp at hk
          · rw [hnone] at hk; simp at hk
        · rw [hnone] at hg; simp at hg
    have hab : a < b := Nat.lt_of_lt_of_le hlt hb
    have hba' : b ≠ a := by
      intro e
      rw [e] at hab
      exact Nat.lt_irrefl a hab
    simpa [Config.withMem, hba'] using h.fresh b hb

def SRunE (sigs : List Sig) (E : List Var) (σ σ' : AState) (live : List Var) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task), SInvE σ (s.vars ++ live) c →
    (c.result.map Val.refs).getD [] = [] → DefersInv σ c.defers →
    (∀ y ∈ rest.flatMap Task.vars, y ∈ live) →
    (∀ y i, σ.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E) →
    ∃ (c' : Config),
      (Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧
        SInvE σ' live c' ∧ DefersInv σ' c'.defers ∧ c'.env = c.env ∧
        c'.result = c.result ∧ c'.defers = c.defers ∧
        (∀ y i, σ'.lookup y = some i → i.ty = Ty.enum Ty.int Ty.int → y ∈ E)) ∨
      (∃ (p : Int), Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs []) ∧
        c'.env = [] ∧ (∀ b, c'.mem b = none) ∧ c'.defers = [] ∧
        c'.result = some (Val.variant true (Val.int p)))

theorem tryEnum_inv_free {sigs : List Sig} {σ σ' : AState} {live : List Var}
    {x okVar : Var} {body : Stmt}
    (h : checkStmt sigs σ live (.tryEnum x okVar body) = .ok σ') :
    ∃ (i : VarInfo) (okTy errTy : Ty) (σb : AState),
      σ.lookup x = some i ∧ i.ty = Ty.enum okTy errTy ∧ i.init = Init.avail ∧
      (okTy.isCopy && errTy.isCopy) = true ∧
      loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none = false ∧
      (σ.lookup okVar).isNone = true ∧
      checkStmt sigs ((okVar, ⟨okTy, Init.avail, []⟩) ::
        σ.update x (fun j => { j with init := Init.moved, loans := [] })) live body = .ok σb ∧
      exitVar σb live [] okVar = .ok σ' := by
  unfold checkStmt at h
  simp only [bind, Except.bind] at h
  cases hx : σ.lookup x with
  | none => simp_all [hx, throw, throwThe, MonadExceptOf.throw]
  | some i =>
    simp only [hx, bind, Except.bind] at h
    cases h1 : (i.init == Init.avail) with
    | false => simp_all [h1, require, throw, throwThe, MonadExceptOf.throw]
    | true =>
      simp only [h1, require, ite_true, bind, Except.bind, pure, Except.pure] at h
      cases h2 : (!loansConflict σ live [] Mode.exclusive [⟨Root.frame x, []⟩] none) with
      | false => simp_all [h2, require, throw, throwThe, MonadExceptOf.throw]
      | true =>
        simp only [h2, ite_true, bind, Except.bind, pure, Except.pure] at h
        cases hty : i.ty with
        | enum okTy errTy =>
          simp only [hty, bind, Except.bind] at h
          cases h3 : (!okTy.hasBorrow && !errTy.hasBorrow) with
          | false => simp_all [h3, require, throw, throwThe, MonadExceptOf.throw]
          | true =>
            simp only [h3, ite_true, bind, Except.bind, pure, Except.pure] at h
            cases h4 : (okTy.wellFormed && errTy.wellFormed) with
            | false => simp_all [h4, require, throw, throwThe, MonadExceptOf.throw]
            | true =>
              simp only [h4, ite_true, bind, Except.bind, pure, Except.pure] at h
              cases h5 : (okTy.isCopy && errTy.isCopy) with
              | false => simp_all [h5, require, throw, throwThe, MonadExceptOf.throw]
              | true =>
                simp only [h5, ite_true, bind, Except.bind, pure, Except.pure] at h
                cases h6 : (σ.lookup okVar).isNone with
                | false => simp_all [h6, require, throw, throwThe, MonadExceptOf.throw]
                | true =>
                  simp only [h6, ite_true, bind, Except.bind, pure, Except.pure] at h
                  cases hb : checkStmt sigs ((okVar, ⟨okTy, Init.avail, []⟩) ::
                      σ.update x (fun j => { j with init := Init.moved, loans := [] }))
                      live body with
                  | error e => simp_all [hb, throw, throwThe, MonadExceptOf.throw]
                  | ok σb =>
                    simp only [hb, bind, Except.bind] at h
                    cases hex : exitVar σb live [] okVar with
                    | error e => simp_all [hex, throw, throwThe, MonadExceptOf.throw]
                    | ok σo =>
                      simp only [hex, bind, Except.bind] at h
                      have hσ' : σo = σ' := by simpa using h
                      exact ⟨i, okTy, errTy, σb, rfl, hty, by simpa using h1, h5,
                        by simpa using h2, by simpa using h6, hb, by rw [← hσ']; exact hex⟩
        | unit => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | int => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | lin => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | box _ => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | pair _ _ => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | sharedRef _ => simp_all [hty, throw, throwThe, MonadExceptOf.throw]
        | mutRef _ => simp_all [hty, throw, throwThe, MonadExceptOf.throw]

theorem run_try_e (sigs : List Sig) {σ σ' : AState} {E : List Var} {live : List Var}
    {x okVar : Var} {body : Stmt}
    {i : VarInfo} {okTy errTy : Ty} {σb : AState}
    (hcheck : checkStmt sigs σ live (.tryEnum x okVar body) = .ok σ')
    (hs : (Stmt.tryEnum x okVar body).scalarTry E = true)
    (hxi : σ.lookup x = some i) (hity : i.ty = Ty.enum okTy errTy)
    (hinit : i.init = Init.avail) (hfree : loansConflict σ live [] Mode.exclusive
      [⟨Root.frame x, []⟩] none = false)
    (hokNone : (σ.lookup okVar).isNone = true)
    (hcb : checkStmt sigs ((okVar, ⟨okTy, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) live body = .ok σb)
    (hex : exitVar σb live [] okVar = .ok σ')
    (hbodyRun : SRunE sigs E ((okVar, ⟨okTy, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) σb live body) :
    SRunE sigs E σ σ' live (.tryEnum x okVar body) := by
  intro c rest hI hres hdef hrest hEall
  simp only [Stmt.scalarTry, Bool.and_eq_true] at hs
  obtain ⟨⟨hxMem, hokNotMem⟩, hbodySc⟩ := hs
  have hxE : x ∈ E := of_decide_eq_true hxMem
  have hokNotE : okVar ∉ E := of_decide_eq_true hokNotMem
  obtain ⟨a, hea⟩ := hI.addr hxi
  rcases hI.vals x i a hxi hea with ⟨_, hc⟩ | ⟨hmv, _, _⟩
  · rcases hc with ⟨ht, _⟩ | ⟨hityInt, tag, pv, hmemVal⟩ | ⟨m, r, ht, _⟩
    · rw [hity] at ht; cases ht
    · have hokTy : okTy = Ty.int ∧ errTy = Ty.int := by
        rw [hity] at hityInt
        cases hityInt
        constructor <;> rfl
      obtain ⟨rfl, rfl⟩ := hokTy
      have hnotMoved : i.init = Init.avail := hinit
      let σx : AState := σ.update x (fun j => { j with init := Init.moved, loans := [] })
      let mGone : Mem := c.mem.set a (some Val.gone)
      let cGone : Config := c.withMem mGone
      have hmove : SInvE σx ((Stmt.tryEnum x okVar body).vars ++ live) cGone := by
        have hm := SInvE.moveEnum hI hxi hea hityInt hinit
        simpa [σx, mGone, cGone] using hm
      have hdefx : DefersInv σx c.defers := by
        apply hdef.transfer
        intro y j hy
        change ∃ k, (σ.update x fun j => { j with init := Init.moved, loans := [] }).lookup y =
          some k ∧ k.ty = j.ty
        rw [update_lookup, hy]
        by_cases hyx : y = x
        · subst hyx
          exact ⟨{ j with init := Init.moved, loans := [] }, by simp, rfl⟩
        · exact ⟨j, by simp [hyx], rfl⟩
      cases tag with
      | true =>
        let pending : List Task := c.defers.map fun entry => Task.run entry.2
        let cClean : Config := { c with
          mem := mGone
          defers := []
          result := some (Val.variant true (Val.int pv)) }
        have hstep : step sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest)) =
            some (cClean.withKs (pending ++ (c.env.map fun p => Task.exitScope p.2))) := by
          simp only [step, stepStmt, Config.withKs]
          have hacc : accessRef (c.withKs rest) [] [] Mode.exclusive (.var x) =
              some ⟨a, []⟩ := by
            have hIl : SInvE σ live (c.withKs rest) :=
              (hI.withKs rest).mono (fun y hy => List.mem_append.mpr (Or.inr hy))
            have hacc' := access_var hIl.injective hIl.cover (by simpa using hres)
              (Cover.nil (c.withKs rest) []) hea Mode.exclusive []
              (fun y hy => hrest y (by simpa [Config.withKs] using hy)) hfree
            simpa [Config.withKs] using hacc'
          have haccRec := hacc
          simp only [Config.withKs] at haccRec
          rw [haccRec]
          simp [Mem.read, Mem.write, hmemVal, Val.getAt, Val.setAt, Val.whole, ensure, cClean,
            mGone, pending]
        have hresClean : (cClean.result.map Val.refs).getD [] = [] := by
          simp [cClean, Val.refs]
        have hrestExit : ∀ y ∈ (c.env.map fun p => Task.exitScope p.2).flatMap Task.vars,
            ∃ i, σx.lookup y = some i ∧ i.ty = Ty.int := by
          intro y hy
          obtain ⟨task, ht, hyt⟩ := List.mem_flatMap.mp hy
          obtain ⟨p, _, rfl⟩ := List.mem_map.mp ht
          simp [Task.vars] at hyt
        have hlive : SInvE σx ((Stmt.tryEnum x okVar body).vars ++ live) cClean :=
          SInvE.withConfig (c := cGone) (c' := cClean) hmove rfl rfl rfl
        obtain ⟨c2, hrC, hI2, he2, hres2, hde2⟩ :=
          run_cleanups_err sigs c.defers σx _ cClean
            (c.env.map fun p => Task.exitScope p.2) hdefx hlive hresClean hrestExit
        obtain ⟨cF, hrE, heF, hmemF, hresF, hdeF⟩ :=
          exits_run_e sigs σx c2 (hI2.mono (fun y hy => by simp at hy))
            (by rw [hres2]; exact hresClean)
        have hdefNil : cF.defers = [] := by
          simpa [cClean, hdeF, hde2]
        refine ⟨cF, Or.inr ⟨pv, ?_, heF, hmemF, hdefNil, ?_⟩⟩
        · have hstep' : Reaches sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest))
              (cClean.withKs (pending ++ (c.env.map fun p => Task.exitScope p.2))) :=
            Reaches.single hstep
          have hrC' : Reaches sigs (cClean.withKs (pending ++ (c.env.map fun p => Task.exitScope p.2)))
              (c2.withKs (c.env.map fun p => Task.exitScope p.2)) := by
            simpa [pending] using hrC
          have hrE' : Reaches sigs (c2.withKs (c.env.map fun p => Task.exitScope p.2))
              (cF.withKs []) := by
            rw [he2] at hrE
            exact hrE
          exact Reaches.trans hstep' (Reaches.trans hrC' hrE')
        · simpa [cClean, hresF, hres2]
      | false =>
        let mNext : Mem := mGone.set c.next (some (Val.int pv))
        let c1 : Config := { c with
          mem := mNext
          next := c.next + 1
          env := (okVar, c.next) :: c.env }
        have hstep : step sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest)) =
            some (c1.withKs (Task.run body :: Task.exitScope c.next :: rest)) := by
          simp only [step, stepStmt, Config.withKs]
          have hacc : accessRef (c.withKs rest) [] [] Mode.exclusive (.var x) =
              some ⟨a, []⟩ := by
            have hIl : SInvE σ live (c.withKs rest) :=
              (hI.withKs rest).mono (fun y hy => List.mem_append.mpr (Or.inr hy))
            have hacc' := access_var hIl.injective hIl.cover (by simpa using hres)
              (Cover.nil (c.withKs rest) []) hea Mode.exclusive []
              (fun y hy => hrest y (by simpa [Config.withKs] using hy)) hfree
            simpa [Config.withKs] using hacc'
          have haccRec := hacc
          simp only [Config.withKs] at haccRec
          rw [haccRec]
          simp [Mem.read, Mem.write, hmemVal, Val.getAt, Val.setAt, Val.whole, ensure, c1,
            mGone, mNext]
        have hokNone' : σ.lookup okVar = none := by
          cases hq : σ.lookup okVar with
          | none => rfl
          | some j => simp [hq] at hokNone
        have hokFresh : okVar ∉ σ.map Prod.fst := lookup_none_not_mem hokNone'
        have hokFreshX : okVar ∉ σx.map Prod.fst := by
          change okVar ∉ (σ.update x fun j => { j with init := Init.moved, loans := [] }).map Prod.fst
          rw [update_keys]
          exact hokFresh
        let entry : VarInfo := ⟨Ty.int, Init.avail, []⟩
        have hentryTy : entry.ty = Ty.int := rfl
        have hpush : SInvE ((okVar, entry) :: σx) (body.vars ++ live) c1 := by
          refine SInvE.push (c := cGone) (c1 := c1) (v := Val.int pv) hmove hokFreshX entry
            rfl rfl rfl rfl ?_ ?_
          · refine Or.inl ⟨hentryTy, pv, rfl⟩
          · intro y hy
            rw [List.mem_append] at hy
            rcases hy with hyb | hyl
            · by_cases hyok : y = okVar
              · exact Or.inl hyok
              · refine Or.inr ?_
                rw [List.mem_append]
                left
                exact List.mem_cons_of_mem _ (List.mem_filter.mpr ⟨hyb, by simp [hyok]⟩)
            · refine Or.inr ?_
              rw [List.mem_append]
              right
              exact hyl
        have hdefArm : DefersInv ((okVar, entry) :: σx) c.defers := by
          apply hdef.transfer
          intro y j hy
          have hyok : y ≠ okVar := fun e => hokFresh (e ▸ key_of_lookup _ _ _ hy)
          rw [lookup_cons_ne okVar y _ _ hyok]
          change ∃ k, (σ.update x fun j => { j with init := Init.moved, loans := [] }).lookup y =
            some k ∧ k.ty = j.ty
          rw [update_lookup, hy]
          by_cases hyx : y = x
          · subst hyx
            exact ⟨{ j with init := Init.moved, loans := [] }, by simp, rfl⟩
          · exact ⟨j, by simp [hyx], rfl⟩
        have hEarm : ∀ y j, ((okVar, entry) :: σx).lookup y = some j →
            j.ty = Ty.enum Ty.int Ty.int → y ∈ E := by
          intro y j hy htye
          by_cases hyok : y = okVar
          · subst hyok
            simp [entry] at hy
            subst hy
            cases htye
          · rw [lookup_cons_ne okVar y _ _ hyok] at hy
            change (σ.update x fun j => { j with init := Init.moved, loans := [] }).lookup y =
              some j at hy
            rw [update_lookup] at hy
            obtain ⟨j0, hj0, hjj⟩ := Option.map_eq_some_iff.mp hy
            by_cases h : y = x
            · subst h
              exact hxE
            · simp only [h, ite_false] at hjj
              subst hjj
              exact hEall y j0 hj0 htye
        have hrestBody : ∀ y ∈ (Task.exitScope c.next :: rest).flatMap Task.vars, y ∈ live := by
          intro y hy
          simp only [List.flatMap_cons, Task.vars, List.mem_append] at hy
          rcases hy with hy | hy
          · simp at hy
          · exact hrest y hy
        obtain ⟨cB, hresB⟩ := hbodyRun c1 (Task.exitScope c.next :: rest) hpush
          (by simpa [c1] using hres) hdefArm hrestBody hEarm
        rcases hresB with
          ⟨hr3, hI3, hdef3, he3, hres3, hde3, hEbody⟩ |
          ⟨p, hrP, heP, hmemP, hdefP, hresP⟩
        · have hres3' : (cB.result.map Val.refs).getD [] = [] := by
            rw [hres3]
            exact hres
          have hfreeExit : loansConflict σb live [] Mode.exclusive [⟨Root.frame okVar, []⟩] none = false :=
            exitVar_free hex
          have henv3 : cB.env = (okVar, c.next) :: c.env := by simpa [c1] using he3
          cases σb with
          | nil =>
            have hk := hI3.keys
            rw [henv3] at hk
            simp at hk
          | cons e σ0 =>
            obtain ⟨y1, info0⟩ := e
            have hk := hI3.keys
            rw [henv3] at hk
            simp only [List.map_cons, List.cons.injEq] at hk
            obtain ⟨hy1, _⟩ := hk
            subst y1
            have hN3 : NodupKeys ((okVar, info0) :: σ0) := hI3.nodup
            obtain ⟨infoE, _, _, hσ'filter⟩ := exitVar_inv hex
            have hσ'eq : σ' = σ0 := by
              rw [hσ'filter]
              exact filter_head hN3
            obtain ⟨c4, hr4, hI4, he4, hres4, hde4⟩ :=
              exit_scope_e sigs cB rest hI3 henv3 hres3' hrest hfreeExit
            have hI4' : SInvE σ' live c4 := by
              rw [hσ'eq]
              exact hI4
            have hdefOut : DefersInv σ' c4.defers := by
              rw [hde4, hde3]
              exact hdef.transfer (checkStmt_types sigs (.tryEnum x okVar body) σ live σ' hcheck)
            have hEout : ∀ y j, σ'.lookup y = some j →
                j.ty = Ty.enum Ty.int Ty.int → y ∈ E := by
              intro y j hy htye
              rw [hσ'filter] at hy
              obtain ⟨hyb, _⟩ := filter_lookup hy
              exact hEbody y j hyb htye
            have hres4' : c4.result = c.result := by rw [hres4, hres3]
            refine ⟨c4, Or.inl ⟨?_, hI4', hdefOut, he4, hres4', ?_, hEout⟩⟩
            · have hstep' : Reaches sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest))
                  (c1.withKs (Task.run body :: Task.exitScope c.next :: rest)) :=
                Reaches.single hstep
              have hr3' : Reaches sigs (c1.withKs (Task.run body :: Task.exitScope c.next :: rest))
                  (cB.withKs (Task.exitScope c.next :: rest)) := hr3
              exact Reaches.step hstep (Reaches.trans hr3 hr4)
            · rw [hde4, hde3]
        · have hstep' : Reaches sigs (c.withKs (Task.run (.tryEnum x okVar body) :: rest))
              (c1.withKs (Task.run body :: Task.exitScope c.next :: rest)) :=
            Reaches.single hstep
          have hrP' : Reaches sigs (c1.withKs (Task.run body :: Task.exitScope c.next :: rest))
              (cB.withKs []) := hrP
          refine ⟨cB, Or.inr ⟨p, ?_, heP, hmemP, hdefP, hresP⟩⟩
          exact Reaches.step hstep hrP
    · rw [hity] at ht; cases m <;> simp [Mode.refTy] at ht
  · rw [hinit] at hmv; cases hmv

end MosaicCore
